#define _POSIX_C_SOURCE 200809L

#include "calynda_internal.h"
#include "car.h"
#include "target.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* calynda_car_helpers.c */
char *qualified_name_to_archive_path(const AstQualifiedName *name);
bool import_is_in_archive(const AstImportDecl *import_decl,
                           const CarArchive *archive);
bool qualified_names_equal(const AstQualifiedName *a, const AstQualifiedName *b);
bool import_already_present(const AstProgram *merged,
                              const AstImportDecl *import_decl);
bool copy_import_decl(AstImportDecl *dst, const AstImportDecl *src);
bool mark_merged_package_import(AstImportDecl *import_decl, const CarArchive *archive);
static bool append_archive_files(CarArchive *dst, const CarArchive *src);

/* Scan to a specific line in a source string (1-based). */
static const char *car_diag_find_line(const char *source, int target_line) {
    int cur = 1;
    if (target_line <= 0 || !source) return NULL;
    while (*source) {
        if (cur == target_line) return source;
        if (*source++ == '\n') cur++;
    }
    return (cur == target_line) ? source : NULL;
}

/* Find the archive source file most likely to contain an error at line:col.
 *
 * Primary heuristic: the correct file will have a non-whitespace character at
 * exactly col_start on that line (the error token starts there). Files that
 * have fewer characters on that line (e.g. a closing "};") will be skipped.
 *
 * Fallback: file with fewest total lines that still has >= target_line lines. */
static const char *car_find_source_for_span(const CarArchive *archive,
                                             char * const *sources,
                                             size_t source_count,
                                             int line, int col_start,
                                             const char **path_out) {
    size_t i;
    const char *best_src = NULL;
    const char *best_path = NULL;
    int best_lines = INT_MAX;

    *path_out = NULL;
    if (!sources || line <= 0) return NULL;

    /* First pass: prefer file where col_start has non-whitespace on that line */
    if (col_start > 0) {
        for (i = 0; i < source_count; i++) {
            const char *line_ptr;
            int line_len;
            if (!sources[i]) continue;
            line_ptr = car_diag_find_line(sources[i], line);
            if (!line_ptr) continue;
            line_len = 0;
            while (line_ptr[line_len] && line_ptr[line_len] != '\n') line_len++;
            if (line_len >= col_start &&
                    (unsigned char)line_ptr[col_start - 1] > ' ') {
                *path_out = archive->files[i].path;
                return sources[i];
            }
        }
    }

    /* Fallback: file with fewest lines that still has >= line lines */
    for (i = 0; i < source_count; i++) {
        const char *p;
        int lines = 1;
        if (!sources[i]) continue;
        for (p = sources[i]; *p; p++)
            if (*p == '\n') lines++;
        if (lines >= line && lines < best_lines) {
            best_lines = lines;
            best_src   = sources[i];
            best_path  = archive->files[i].path;
        }
    }
    *path_out = best_path;
    return best_src;
}

static void car_print_type_checker_notices(const CarArchive *archive,
                                           char * const *sources,
                                           size_t source_count,
                                           const TypeChecker *checker) {
    size_t i;

    if (!archive || !checker) {
        return;
    }

    for (i = 0; i < type_checker_warning_count(checker); i++) {
        const TypeCheckError *warning = type_checker_get_warning_at(checker, i);
        const char *err_path;
        const char *err_src;

        if (!warning) {
            continue;
        }
        err_src = car_find_source_for_span(archive, sources, source_count,
                                           warning->primary_span.start_line,
                                           warning->primary_span.start_column,
                                           &err_path);
        calynda_print_diagnostic(err_path ? err_path : "car", err_src,
                                 warning->primary_span.start_line,
                                 warning->primary_span.start_column,
                                 warning->primary_span.end_column,
                                 "warning", warning->message);
        if (warning->has_related_span)
            calynda_print_related_location(warning->related_span.start_line,
                    warning->related_span.start_column);
    }

    for (i = 0; i < type_checker_advisory_count(checker); i++) {
        const TypeCheckError *advisory = type_checker_get_advisory_at(checker, i);
        const char *err_path;
        const char *err_src;

        if (!advisory) {
            continue;
        }
        err_src = car_find_source_for_span(archive, sources, source_count,
                                           advisory->primary_span.start_line,
                                           advisory->primary_span.start_column,
                                           &err_path);
        calynda_print_diagnostic(err_path ? err_path : "car", err_src,
                                 advisory->primary_span.start_line,
                                 advisory->primary_span.start_column,
                                 advisory->primary_span.end_column,
                                 "advisory", advisory->message);
        if (advisory->has_related_span)
            calynda_print_related_location(advisory->related_span.start_line,
                    advisory->related_span.start_column);
    }
}

/* ----------------------------------------------------------------
 *  Public API
 * ---------------------------------------------------------------- */

int calynda_compile_car_to_machine_program(const CarArchive *archive,
                                           MachineProgram *machine_program,
                                           const TargetDescriptor *target,
                                           const CarArchive *archive_deps,
                                           size_t archive_dep_count) {
    const CarArchive *source_archive = archive;
    CarArchive combined_archive;
    bool has_combined_archive = false;
    size_t file_count;
    size_t i, j;
    int exit_code = 0;

    /* Per-file parsing state */
    char **sources = NULL;
    Parser *parsers = NULL;
    AstProgram *programs = NULL;
    bool *parsed = NULL;

    /* Merged program and pipeline state */
    AstProgram merged;
    SymbolTable symbols;
    TypeChecker checker;
    HirProgram hir_program;
    MirProgram mir_program;
    LirProgram lir_program;
    CodegenProgram codegen_program;
    const SymbolTableError *symbol_error;
    const TypeCheckError *type_error;

    if (!archive || !machine_program) {
        return 1;
    }

    if (archive_dep_count > 0) {
        size_t dep_index;

        car_archive_init(&combined_archive);
        if (!append_archive_files(&combined_archive, archive)) {
            fprintf(stderr, "car: %s\n", car_archive_get_error(&combined_archive));
            car_archive_free(&combined_archive);
            return 1;
        }
        for (dep_index = 0; dep_index < archive_dep_count; dep_index++) {
            if (!append_archive_files(&combined_archive, &archive_deps[dep_index])) {
                fprintf(stderr, "car: %s\n", car_archive_get_error(&combined_archive));
                car_archive_free(&combined_archive);
                return 1;
            }
        }
        source_archive = &combined_archive;
        has_combined_archive = true;
    }

    file_count = source_archive->file_count;
    if (file_count == 0) {
        fprintf(stderr, "car: archive contains no files\n");
        if (has_combined_archive) {
            car_archive_free(&combined_archive);
        }
        return 1;
    }

    /* Allocate per-file arrays */
    sources = calloc(file_count, sizeof(*sources));
    parsers = calloc(file_count, sizeof(*parsers));
    programs = calloc(file_count, sizeof(*programs));
    parsed = calloc(file_count, sizeof(*parsed));
    if (!sources || !parsers || !programs || !parsed) {
        fprintf(stderr, "car: out of memory\n");
        exit_code = 1;
        goto cleanup_parse;
    }

    /* ---- Phase 1: Parse all files ---- */
    for (i = 0; i < file_count; i++) {
        const CarFile *file = &source_archive->files[i];
        const ParserError *parse_error;

        /* Make a mutable copy of the source (parser may modify) */
        sources[i] = malloc(file->content_length + 1);
        if (!sources[i]) {
            fprintf(stderr, "car: out of memory for %s\n", file->path);
            exit_code = 1;
            goto cleanup_parse;
        }
        memcpy(sources[i], file->content, file->content_length);
        sources[i][file->content_length] = '\0';

        parser_init(&parsers[i], sources[i]);
        ast_program_init(&programs[i]);

        if (!parser_parse_program(&parsers[i], &programs[i])) {
            parse_error = parser_get_error(&parsers[i]);
            if (parse_error) {
                int col_end = parse_error->token.column +
                              (int)(parse_error->token.length > 0
                                    ? parse_error->token.length - 1 : 0);
                calynda_print_diagnostic(file->path, sources[i],
                                         parse_error->token.line,
                                         parse_error->token.column, col_end,
                                         "parse error", parse_error->message);
            }
            exit_code = 1;
            goto cleanup_parse;
        }
        parsed[i] = true;
    }

    /* ---- Phase 2: Build merged program ---- */
    ast_program_init(&merged);

    /* Transfer top-level declarations from all files */
    for (i = 0; i < file_count; i++) {
        AstProgram *prog = &programs[i];

        for (j = 0; j < prog->top_level_count; j++) {
            if (!ast_program_add_top_level_decl(&merged,
                                                prog->top_level_decls[j])) {
                fprintf(stderr, "car: out of memory during merge\n");
                exit_code = 1;
                goto cleanup_merged;
            }
            /* Ownership transferred — null out in source program */
            prog->top_level_decls[j] = NULL;
        }

        /* Collect non-archive imports (deduplicated) */
        for (j = 0; j < prog->import_count; j++) {
            AstImportDecl *imp = &prog->imports[j];

            bool in_archive = import_is_in_archive(imp, source_archive);

            /*
             * A package from the archive is already part of the merged
             * program, so importing its names (selectively or with a
             * wildcard) needs nothing more. Importing the package itself
             * is kept: it is what gives `package.member` a meaning.
             */
            if (in_archive &&
                imp->kind != AST_IMPORT_PLAIN && imp->kind != AST_IMPORT_ALIAS) {
                continue;
            }
            if (import_already_present(&merged, imp)) {
                continue; /* Already added */
            }

            {
                AstImportDecl copy;
                if (!copy_import_decl(&copy, imp) ||
                    (in_archive && !mark_merged_package_import(&copy, source_archive))) {
                    ast_import_decl_free(&copy);
                    fprintf(stderr, "car: out of memory copying import\n");
                    exit_code = 1;
                    goto cleanup_merged;
                }
                if (!ast_program_add_import(&merged, &copy)) {
                    ast_import_decl_free(&copy);
                    fprintf(stderr, "car: out of memory adding import\n");
                    exit_code = 1;
                    goto cleanup_merged;
                }
            }
        }
    }

    /* ---- Phase 3: Normal compilation pipeline on merged program ---- */
    symbol_table_init(&symbols);
    type_checker_init(&checker);
    hir_program_init(&hir_program);
    mir_program_init(&mir_program);
    lir_program_init(&lir_program);
    codegen_program_init(&codegen_program);
    machine_program_init(machine_program);

    if (!symbol_table_build_with_archive_deps(&symbols, &merged,
                                              archive_deps,
                                              archive_dep_count)) {
        symbol_error = symbol_table_get_error(&symbols);
        if (symbol_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                symbol_error->primary_span.start_line,
                symbol_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                symbol_error->primary_span.start_line,
                symbol_error->primary_span.start_column,
                symbol_error->primary_span.end_column,
                "semantic error", symbol_error->message);
            if (symbol_error->has_related_span)
                calynda_print_related_location(symbol_error->related_span.start_line,
                        symbol_error->related_span.start_column);
        } else {
            size_t fi;
            fprintf(stderr, "car: internal compiler error: semantic pass failed without a diagnostic\n");
            fprintf(stderr, "   This is a compiler bug. Archive files compiled:\n");
            for (fi = 0; fi < file_count; fi++) {
                fprintf(stderr, "     %s\n", source_archive->files[fi].path);
            }
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }
    type_checker_set_global_strict_race_check(calynda_get_global_strict_race_check());
    type_checker_set_global_performance_warnings(calynda_get_global_performance_warnings());
    type_checker_set_global_performance_advisories(calynda_get_global_performance_advisories());
    type_checker_set_global_size_focus(calynda_get_global_size_focus());
    if (!type_checker_check_program(&checker, &merged, &symbols)) {
        type_error = type_checker_get_error(&checker);
        if (type_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                type_error->primary_span.start_line,
                type_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                type_error->primary_span.start_line,
                type_error->primary_span.start_column,
                type_error->primary_span.end_column,
                "type error", type_error->message);
            if (type_error->has_related_span)
                calynda_print_related_location(type_error->related_span.start_line,
                        type_error->related_span.start_column);
        } else {
            size_t fi;
            fprintf(stderr, "car: internal compiler error: type check failed without a diagnostic\n");
            fprintf(stderr, "   This is a compiler bug. Archive files compiled:\n");
            for (fi = 0; fi < file_count; fi++) {
                fprintf(stderr, "     %s\n", source_archive->files[fi].path);
            }
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }
    car_print_type_checker_notices(source_archive, sources, file_count, &checker);
    if (!hir_build_program(&hir_program, &merged, &symbols, &checker)) {
        const HirBuildError *hir_error = hir_get_error(&hir_program);
        if (hir_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                hir_error->primary_span.start_line,
                hir_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                hir_error->primary_span.start_line,
                hir_error->primary_span.start_column,
                hir_error->primary_span.end_column,
                "HIR error", hir_error->message);
            if (hir_error->has_related_span)
                calynda_print_related_location(hir_error->related_span.start_line,
                        hir_error->related_span.start_column);
        } else {
            fprintf(stderr, "car: HIR lowering failed\n");
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }
    if (!mir_build_program(&mir_program, &hir_program,
                           calynda_get_global_bounds_check())) {
        const MirBuildError *mir_error = mir_get_error(&mir_program);
        if (mir_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                mir_error->primary_span.start_line,
                mir_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                mir_error->primary_span.start_line,
                mir_error->primary_span.start_column,
                mir_error->primary_span.end_column,
                "MIR error", mir_error->message);
        } else {
            fprintf(stderr, "car: MIR lowering failed\n");
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }
    if (!lir_build_program(&lir_program, &mir_program)) {
        const LirBuildError *lir_error = lir_get_error(&lir_program);
        if (lir_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                lir_error->primary_span.start_line,
                lir_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                lir_error->primary_span.start_line,
                lir_error->primary_span.start_column,
                lir_error->primary_span.end_column,
                "LIR error", lir_error->message);
            if (lir_error->has_related_span)
                calynda_print_related_location(lir_error->related_span.start_line,
                        lir_error->related_span.start_column);
        } else {
            fprintf(stderr, "car: LIR lowering failed\n");
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }
    if (!codegen_build_program(&codegen_program, &lir_program, target)) {
        const CodegenBuildError *codegen_error = codegen_get_error(&codegen_program);
        if (codegen_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                codegen_error->primary_span.start_line,
                codegen_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                codegen_error->primary_span.start_line,
                codegen_error->primary_span.start_column,
                codegen_error->primary_span.end_column,
                "codegen error", codegen_error->message);
            if (codegen_error->has_related_span)
                calynda_print_related_location(codegen_error->related_span.start_line,
                        codegen_error->related_span.start_column);
        } else {
            fprintf(stderr, "car: codegen lowering failed\n");
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }
    if (!machine_build_program(machine_program,
                               &lir_program,
                               &codegen_program,
                               &hir_program)) {
        const MachineBuildError *machine_error = machine_get_error(machine_program);
        if (machine_error) {
            const char *err_path;
            const char *err_src = car_find_source_for_span(
                source_archive, sources, file_count,
                machine_error->primary_span.start_line,
                machine_error->primary_span.start_column, &err_path);
            calynda_print_diagnostic(
                err_path ? err_path : "car", err_src,
                machine_error->primary_span.start_line,
                machine_error->primary_span.start_column,
                machine_error->primary_span.end_column,
                "machine error", machine_error->message);
            if (machine_error->has_related_span)
                calynda_print_related_location(machine_error->related_span.start_line,
                        machine_error->related_span.start_column);
        } else {
            fprintf(stderr, "car: machine code generation failed\n");
        }
        exit_code = 1;
        goto cleanup_pipeline;
    }

cleanup_pipeline:
    type_checker_set_global_strict_race_check(false);
    type_checker_set_global_performance_warnings(true);
    type_checker_set_global_performance_advisories(false);
    type_checker_set_global_size_focus(false);
    codegen_program_free(&codegen_program);
    lir_program_free(&lir_program);
    mir_program_free(&mir_program);
    hir_program_free(&hir_program);
    type_checker_free(&checker);
    symbol_table_free(&symbols);

cleanup_merged:
    ast_program_free(&merged);

cleanup_parse:
    if (programs) {
        for (i = 0; i < file_count; i++) {
            if (parsed && parsed[i]) {
                ast_program_free(&programs[i]);
            }
        }
    }
    if (parsers) {
        for (i = 0; i < file_count; i++) {
            parser_free(&parsers[i]);
        }
    }
    if (sources) {
        for (i = 0; i < file_count; i++) {
            free(sources[i]);
        }
    }
    free(sources);
    free(parsers);
    free(programs);
    free(parsed);
    if (has_combined_archive) {
        car_archive_free(&combined_archive);
    }

    return exit_code;
}

static bool append_archive_files(CarArchive *dst, const CarArchive *src) {
    size_t i;

    if (!dst || !src) {
        return false;
    }

    for (i = 0; i < src->file_count; i++) {
        if (!car_archive_add_file(dst,
                                  src->files[i].path,
                                  src->files[i].content,
                                  src->files[i].content_length)) {
            return false;
        }
    }

    return true;
}
