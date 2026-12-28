#define _POSIX_C_SOURCE 200809L

#include "calynda_internal.h"
#include "native_link.h"
#include "../surface/builtins.h"

#include <stdlib.h>
#include <string.h>

/*
 * `calynda check` and `calynda surface`: the compiler's answers for tools.
 *
 * Editors, the MCP server and CI ask the compiler what a program means and
 * what the language contains instead of keeping their own parser or their
 * own word lists.
 */

/* ---- calynda check ------------------------------------------------------ */

typedef struct {
    FILE *out;
    bool  wrote_any;
} CheckSymbolWriter;

static void check_write_symbols(const AstProgram *program,
                                const SymbolTable *symbols,
                                const TypeChecker *checker,
                                void *context) {
    CheckSymbolWriter *writer = context;
    const Scope *root = symbol_table_root_scope(symbols);
    size_t i;

    (void)program;
    if (!root) {
        return;
    }
    for (i = 0; i < root->symbol_count; i++) {
        const Symbol *symbol = root->symbols[i];
        const TypeCheckInfo *info;
        char type_text[128];

        if (!symbol || !symbol->name ||
            symbol->kind == SYMBOL_KIND_PACKAGE || symbol->kind == SYMBOL_KIND_IMPORT) {
            continue;
        }
        fputs(writer->wrote_any ? ",\n    {" : "\n    {", writer->out);
        writer->wrote_any = true;
        fputs("\"name\": ", writer->out);
        calynda_json_write_string(writer->out, symbol->name);
        fputs(", \"kind\": ", writer->out);
        calynda_json_write_string(writer->out, symbol_kind_name(symbol->kind));
        info = type_checker_get_symbol_info(checker, symbol);
        if (info) {
            /* A function declared with a lambda is described by what it
             * returns and its parameter names; anything else, a variable or
             * alias of function type included, by its type. */
            bool is_function = info->is_callable && symbol->kind != SYMBOL_KIND_TYPE_ALIAS &&
                               !(info->parameters && info->parameters->types_only);
            CheckedType shown = is_function ? info->callable_return_type : info->type;

            if (checked_type_to_string(shown, type_text, sizeof(type_text))) {
                fputs(is_function ? ", \"returns\": " : ", \"type\": ", writer->out);
                calynda_json_write_string(writer->out, type_text);
            }
            if (is_function && info->parameters) {
                size_t p;

                fputs(", \"parameters\": [", writer->out);
                for (p = 0; p < info->parameters->count; p++) {
                    if (p > 0) {
                        fputs(", ", writer->out);
                    }
                    calynda_json_write_string(writer->out, info->parameters->items[p].name);
                }
                fputc(']', writer->out);
            }
        }
        fprintf(writer->out, ", \"line\": %d, \"column\": %d",
                symbol->declaration_span.start_line,
                symbol->declaration_span.start_column);
        if (symbol->is_exported) {
            fputs(", \"exported\": true", writer->out);
        }
        if (symbol->is_final) {
            fputs(", \"final\": true", writer->out);
        }
        fputc('}', writer->out);
    }
}

static void check_report_boot(void *context, const char *kind, const char *message) {
    calynda_report_message(context, kind, "%s", message);
}

/* Compiles as far as assembly text, which is everything short of linking. */
static int check_compile(const char *path,
                         const TargetDescriptor *target,
                         const CarArchive *archive_deps,
                         size_t archive_dep_count) {
    MachineProgram machine_program;
    char *assembly;
    bool is_boot;
    int exit_code;

    if (has_car_extension(path)) {
        CarArchive archive;

        car_archive_init(&archive);
        if (!car_archive_read(&archive, path)) {
            calynda_report_message(path, "error", "%s", car_archive_get_error(&archive));
            car_archive_free(&archive);
            return 66;
        }
        exit_code = calynda_compile_car_to_machine_program(&archive, &machine_program, target,
                                                           archive_deps, archive_dep_count);
        car_archive_free(&archive);
    } else {
        exit_code = calynda_compile_to_machine_program(path, &machine_program, target,
                                                       archive_deps, archive_dep_count);
    }
    if (exit_code != 0) {
        return exit_code;
    }

    is_boot = machine_program_has_boot(&machine_program);
    assembly = asm_emit_program_to_string(&machine_program);
    machine_program_free(&machine_program);
    if (!assembly) {
        calynda_report_message(path, "codegen error", "failed to render native assembly%s%s",
                               asm_emit_last_error() ? ": " : "",
                               asm_emit_last_error() ? asm_emit_last_error() : "");
        return 1;
    }
    if (is_boot &&
        !calynda_native_boot_preflight_report(assembly, check_report_boot, (void *)path)) {
        exit_code = 1;
    }
    free(assembly);
    return exit_code;
}

/* The spelling --target accepts for this target. */
static const char *check_target_option_name(const TargetDescriptor *target) {
    static const char *const names[] = { "x86_64", "aarch64", "riscv64" };
    size_t i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        bool found = false;

        if (target_kind_from_name(names[i], &found) == target->kind && found) {
            return names[i];
        }
    }
    return target->name;
}

int calynda_command_check(const char *program_name, int argc, char **argv) {
    CalyndaCompileOptions options;
    CarArchive *archive_deps = NULL;
    size_t archive_dep_count = 0;
    CheckSymbolWriter writer;
    char *symbols_text = NULL;
    size_t symbols_size = 0;
    bool json = false;
    int exit_code;
    int i;
    int kept = 0;

    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0) {
            json = true;
        } else {
            argv[kept++] = argv[i];
        }
    }
    argc = kept;

    calynda_compile_options_init(&options);
    if (!calynda_parse_compile_options(&argc, &argv, &options, stderr) || argc != 1) {
        calynda_print_usage(stderr, program_name);
        calynda_compile_options_free(&options);
        return 64;
    }
    if (!calynda_load_archive_dependencies(&options, &archive_deps,
                                           &archive_dep_count, stderr)) {
        calynda_compile_options_free(&options);
        return 66;
    }
    calynda_apply_compile_options(&options);

    if (!json) {
        exit_code = check_compile(argv[0], options.target, archive_deps, archive_dep_count);
        calynda_free_archive_dependencies(archive_deps, archive_dep_count);
        calynda_compile_options_free(&options);
        return exit_code;
    }

    writer.out = open_memstream(&symbols_text, &symbols_size);
    writer.wrote_any = false;
    if (!writer.out) {
        fprintf(stderr, "%s: out of memory\n", program_name);
        calynda_free_archive_dependencies(archive_deps, archive_dep_count);
        calynda_compile_options_free(&options);
        return 1;
    }
    calynda_diagnostics_capture(true);
    calynda_set_frontend_observer(check_write_symbols, &writer);
    exit_code = check_compile(argv[0], options.target, archive_deps, archive_dep_count);
    calynda_set_frontend_observer(NULL, NULL);
    calynda_diagnostics_capture(false);
    fclose(writer.out);

    if (exit_code != 0 && calynda_diagnostics_error_count() == 0) {
        /* Never report failure without saying why. */
        calynda_diagnostics_capture(true);
        calynda_report_message(argv[0], "error",
                               "the compiler stopped without a diagnostic (status %d)", exit_code);
        calynda_diagnostics_capture(false);
    }

    fputs("{\n  \"file\": ", stdout);
    calynda_json_write_string(stdout, strcmp(argv[0], "-") == 0 ? "<stdin>" : argv[0]);
    fprintf(stdout, ",\n  \"ok\": %s", exit_code == 0 ? "true" : "false");
    fputs(",\n  \"target\": ", stdout);
    calynda_json_write_string(stdout, check_target_option_name(options.target));
    fputs(",\n  \"diagnostics\": ", stdout);
    calynda_diagnostics_write_json(stdout);
    fprintf(stdout, ",\n  \"symbols\": [%s%s]\n}\n",
            symbols_text ? symbols_text : "", writer.wrote_any ? "\n  " : "");

    free(symbols_text);
    calynda_diagnostics_reset();
    calynda_free_archive_dependencies(archive_deps, archive_dep_count);
    calynda_compile_options_free(&options);
    return exit_code == 0 ? 0 : 1;
}

/* ---- calynda surface ---------------------------------------------------- */

/*
 * One row of a section. `number` is used by sections that have one (bits,
 * arity); `extra` is a second number (bytes) or -1.
 */
typedef struct {
    const char *name;
    const char *detail;   /* category, kind, aliased type or module */
    const char *summary;  /* NULL if the section has none */
    int         number;
    int         extra;
} SurfaceRow;

static const SurfaceRow SURFACE_KEYWORDS[] = {
#define CALYNDA_KEYWORD(spelling, id, category, summary) { spelling, #category, summary, -1, -1 },
#include "../surface/keywords.def"
#undef CALYNDA_KEYWORD
};

static const SurfaceRow SURFACE_TYPES[] = {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) \
    { spelling, #kind, NULL, value_bits, memory_bytes },
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
};

/* `detail` is the primitive's id here; it is looked up to get the spelling. */
static const SurfaceRow SURFACE_ALIASES[] = {
#define CALYNDA_TYPE_ALIAS(spelling, token_id, primitive_id) { spelling, #primitive_id, NULL, -1, -1 },
#include "../surface/types.def"
#undef CALYNDA_TYPE_ALIAS
};

static const char *const SURFACE_PRIMITIVE_IDS[] = {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) #id,
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
};

static const SurfaceRow SURFACE_CONSTRAINT_TYPES[] = {
#define CALYNDA_CONSTRAINT_TYPE(name, summary) { name, NULL, summary, -1, -1 },
#include "../surface/builtins.def"
#undef CALYNDA_CONSTRAINT_TYPE
};

static const SurfaceRow SURFACE_MEMORY_OPS[] = {
#define CALYNDA_MEMORY_OP(name, id, arity, summary) { name, NULL, summary, arity, -1 },
#include "../surface/builtins.def"
#undef CALYNDA_MEMORY_OP
};

#define SURFACE_COUNT(rows) (sizeof(rows) / sizeof((rows)[0]))

static void surface_write_lowercase(FILE *out, const char *text) {
    fputc('"', out);
    for (; *text != '\0'; text++) {
        fputc((*text >= 'A' && *text <= 'Z') ? *text - 'A' + 'a' : *text, out);
    }
    fputc('"', out);
}

/*
 * Writes `"section": [ {...}, ... ]`. `detail_key` names the detail column
 * (NULL to leave it out) and `number_key` / `extra_key` the numeric ones.
 */
static void surface_write_section(FILE *out, const char *section,
                                  const SurfaceRow *rows, size_t count,
                                  const char *detail_key, bool lowercase_detail,
                                  const char *number_key, const char *extra_key) {
    size_t i;

    fprintf(out, ",\n  \"%s\": [", section);
    for (i = 0; i < count; i++) {
        fputs(i == 0 ? "\n    {\"name\": " : ",\n    {\"name\": ", out);
        calynda_json_write_string(out, rows[i].name);
        if (detail_key && rows[i].detail) {
            fprintf(out, ", \"%s\": ", detail_key);
            if (lowercase_detail) {
                surface_write_lowercase(out, rows[i].detail);
            } else {
                calynda_json_write_string(out, rows[i].detail);
            }
        }
        if (number_key) {
            fprintf(out, ", \"%s\": %d", number_key, rows[i].number);
        }
        if (extra_key) {
            fprintf(out, ", \"%s\": %d", extra_key, rows[i].extra);
        }
        if (rows[i].summary) {
            fputs(", \"summary\": ", out);
            calynda_json_write_string(out, rows[i].summary);
        }
        fputc('}', out);
    }
    fputs("\n  ]", out);
}

static void surface_write_json(FILE *out) {
    static const char *const builtin_kinds[] = { "query", "list", "system" };
    /* The names --target accepts. */
    static const char *const target_names[] = { "x86_64", "aarch64", "riscv64" };
    bool wrote = false;
    size_t i;
    size_t t;

    fputs("{\n  \"name\": ", out);
    calynda_json_write_string(out, calynda_cli_name());
    fputs(",\n  \"version\": ", out);
    calynda_json_write_string(out, calynda_cli_version());

    surface_write_section(out, "keywords", SURFACE_KEYWORDS, SURFACE_COUNT(SURFACE_KEYWORDS),
                          "category", true, NULL, NULL);
    surface_write_section(out, "types", SURFACE_TYPES, SURFACE_COUNT(SURFACE_TYPES),
                          "kind", true, "bits", "bytes");

    fputs(",\n  \"typeAliases\": [", out);
    for (i = 0; i < SURFACE_COUNT(SURFACE_ALIASES); i++) {
        const char *type_name = SURFACE_ALIASES[i].detail;

        for (t = 0; t < SURFACE_COUNT(SURFACE_PRIMITIVE_IDS); t++) {
            if (strcmp(SURFACE_PRIMITIVE_IDS[t], SURFACE_ALIASES[i].detail) == 0) {
                type_name = SURFACE_TYPES[t].name;
            }
        }
        fputs(i == 0 ? "\n    {\"name\": " : ",\n    {\"name\": ", out);
        calynda_json_write_string(out, SURFACE_ALIASES[i].name);
        fputs(", \"type\": ", out);
        calynda_json_write_string(out, type_name);
        fputc('}', out);
    }
    fputs("\n  ]", out);

    surface_write_section(out, "constraintTypes", SURFACE_CONSTRAINT_TYPES,
                          SURFACE_COUNT(SURFACE_CONSTRAINT_TYPES), NULL, false, NULL, NULL);

    fputs(",\n  \"builtinTypes\": [", out);
    for (i = 0; i < CALYNDA_BUILTIN_TYPE_COUNT; i++) {
        fputs(i == 0 ? "\n    {\"name\": " : ",\n    {\"name\": ", out);
        calynda_json_write_string(out, CALYNDA_BUILTIN_TYPES[i].name);
        fputs(", \"summary\": ", out);
        calynda_json_write_string(out, CALYNDA_BUILTIN_TYPES[i].summary);
        fputc('}', out);
    }
    fputs("\n  ]", out);

    fputs(",\n  \"builtinFunctions\": [", out);
    for (i = 0; i < CALYNDA_BUILTIN_FUNCTION_COUNT; i++) {
        fputs(i == 0 ? "\n    {\"name\": " : ",\n    {\"name\": ", out);
        calynda_json_write_string(out, CALYNDA_BUILTIN_FUNCTIONS[i].name);
        fprintf(out, ", \"kind\": \"%s\", \"arity\": %zu, \"summary\": ",
                builtin_kinds[CALYNDA_BUILTIN_FUNCTIONS[i].kind],
                CALYNDA_BUILTIN_FUNCTIONS[i].arity);
        calynda_json_write_string(out, CALYNDA_BUILTIN_FUNCTIONS[i].summary);
        fputc('}', out);
    }
    fputs("\n  ]", out);

    surface_write_section(out, "memoryOperations", SURFACE_MEMORY_OPS,
                          SURFACE_COUNT(SURFACE_MEMORY_OPS), NULL, false, "arity", NULL);

    fputs(",\n  \"moduleMembers\": [", out);
    for (i = 0; i < CALYNDA_MODULE_MEMBER_COUNT; i++) {
        fputs(i == 0 ? "\n    {\"module\": " : ",\n    {\"module\": ", out);
        calynda_json_write_string(out, CALYNDA_MODULE_MEMBERS[i].module);
        fputs(", \"name\": ", out);
        calynda_json_write_string(out, CALYNDA_MODULE_MEMBERS[i].name);
        fputs(", \"summary\": ", out);
        calynda_json_write_string(out, CALYNDA_MODULE_MEMBERS[i].summary);
        fputc('}', out);
    }
    fputs("\n  ]", out);

    fputs(",\n  \"targets\": [", out);
    for (i = 0; i < SURFACE_COUNT(target_names); i++) {
        bool found = false;

        (void)target_kind_from_name(target_names[i], &found);
        if (!found) {
            continue;
        }
        fputs(wrote ? ", " : "", out);
        calynda_json_write_string(out, target_names[i]);
        wrote = true;
    }
    fputs("]\n}\n", out);
}

int calynda_command_surface(const char *program_name, int argc, char **argv) {
    /* JSON is the only format; --json is accepted so callers can be explicit. */
    if (argc > 1 || (argc == 1 && strcmp(argv[0], "--json") != 0)) {
        calynda_print_usage(stderr, program_name);
        return 64;
    }
    surface_write_json(stdout);
    return 0;
}
