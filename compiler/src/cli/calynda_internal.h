#ifndef CALYNDA_INTERNAL_H
#define CALYNDA_INTERNAL_H

#include "calynda_metadata.h"
#include "asm_emit.h"
#include "bytecode.h"
#include "car.h"
#include "parser.h"
#include "symbol_table.h"
#include "target.h"
#include "type_checker.h"

#include <limits.h>
#include <stdio.h>
#include <stdbool.h>

typedef enum {
    CALYNDA_EMIT_MODE_ASM = 0,
    CALYNDA_EMIT_MODE_BYTECODE
} CalyndaEmitMode;

typedef enum {
    CALYNDA_GC_MARKSWEEP = 0, /* default: conservative mark-and-sweep */
    CALYNDA_GC_LEGACY         /* append-only registry, no collection */
} CalyndaGcMode;

typedef struct {
    bool manual_bounds_check;
    bool strict_race_check;
    bool performance_warnings;
    bool performance_advisories;
    bool size_focus;
    bool debug_symbols;         /* --debug: do not strip the output */
    CalyndaGcMode gc_mode;
    const char *gc_plugin_path; /* NULL unless --gc-plugin was passed */
    const TargetDescriptor *target;
    char **archive_paths;
    size_t archive_count;
    size_t archive_capacity;
} CalyndaCompileOptions;

/* calynda_compile.c */
int calynda_compile_to_machine_program(const char *path,
                                       MachineProgram *machine_program,
                                       const TargetDescriptor *target,
                                       const CarArchive *archive_deps,
                                       size_t archive_dep_count);
int calynda_emit_bytecode_file(const char *path, FILE *out);
/*
 * Called once the program has passed type checking, while the syntax tree,
 * symbols and types are still alive. `calynda check` uses it to list the
 * program's declarations. Pass NULL to remove it.
 */
typedef void (*CalyndaFrontendObserver)(const AstProgram *program,
                                        const SymbolTable *symbols,
                                        const TypeChecker *checker,
                                        void *context);
void calynda_set_frontend_observer(CalyndaFrontendObserver observer, void *context);
void calynda_compile_options_init(CalyndaCompileOptions *options);
void calynda_compile_options_free(CalyndaCompileOptions *options);
void calynda_apply_compile_options(const CalyndaCompileOptions *options);
void calynda_set_global_bounds_check(bool enabled);
bool calynda_get_global_bounds_check(void);
void calynda_set_global_strict_race_check(bool enabled);
bool calynda_get_global_strict_race_check(void);
void calynda_set_global_performance_warnings(bool enabled);
void calynda_set_global_performance_advisories(bool enabled);
bool calynda_get_global_performance_warnings(void);
bool calynda_get_global_performance_advisories(void);
void calynda_set_global_size_focus(bool enabled);
bool calynda_get_global_size_focus(void);
bool calynda_get_global_debug_symbols(void);
CalyndaGcMode calynda_get_global_gc_mode(void);
const char *calynda_get_gc_plugin_path(void);

/* calynda_car.c */
int calynda_compile_car_to_machine_program(const CarArchive *archive,
                                           MachineProgram *machine_program,
                                           const TargetDescriptor *target,
                                           const CarArchive *archive_deps,
                                           size_t archive_dep_count);

/* calynda_utils.c */
char *calynda_read_entire_file(const char *path);
bool calynda_executable_directory(char *buffer, size_t buffer_size);
bool calynda_write_temp_file(const char *prefix,
                             const char *contents,
                             char *path_buffer,
                             size_t buffer_size);
int calynda_run_linker(const char *assembly_path,
                       const char *runtime_object_path,
                       const char *output_path,
                       const TargetDescriptor *target,
                       bool is_boot);
int calynda_run_child_process(const char *path, char *const argv[]);

/* calynda_diagnostics.c */
void calynda_print_diagnostic(const char *path, const char *source,
                              int line, int col_start, int col_end,
                              const char *kind, const char *message);
/* Attaches a second location to the diagnostic just reported. */
void calynda_print_related_location(int line, int column);
/* A diagnostic with no source position. `kind` is as for the above. */
void calynda_report_message(const char *path, const char *kind, const char *format, ...);
/* While on, diagnostics are collected for JSON output, not printed. */
void calynda_diagnostics_capture(bool enabled);
void calynda_diagnostics_reset(void);
size_t calynda_diagnostics_error_count(void);
void calynda_diagnostics_write_json(FILE *out);
void calynda_json_write_string(FILE *out, const char *text);

/* calynda.c */
bool has_car_extension(const char *path);

/* calynda_commands.c */
void calynda_print_usage(FILE *out, const char *program_name);
void calynda_print_version(FILE *out);
bool calynda_parse_compile_options(int *argc, char ***argv,
                                   CalyndaCompileOptions *options,
                                   FILE *err);
bool calynda_load_archive_dependencies(const CalyndaCompileOptions *options,
                                       CarArchive **archives_out,
                                       size_t *archive_count_out,
                                       FILE *err);
void calynda_free_archive_dependencies(CarArchive *archives,
                                       size_t archive_count);
int calynda_command_asm(const char *program_name, int argc, char **argv);
/* calynda_check.c */
int calynda_command_check(const char *program_name, int argc, char **argv);
int calynda_command_surface(const char *program_name, int argc, char **argv);
int calynda_command_bytecode(const char *program_name, int argc, char **argv);
int calynda_command_build(const char *program_name, int argc, char **argv);
int calynda_command_pack(const char *program_name, int argc, char **argv);
int calynda_command_run(const char *program_name, int argc, char **argv);
int calynda_build_program_file(const char *source_path,
                               const char *output_path,
                               const TargetDescriptor *target,
                               const CarArchive *archive_deps,
                               size_t archive_dep_count);
int calynda_run_program_file(const char *source_path,
                             int argc, char **argv,
                             const TargetDescriptor *target,
                             const CarArchive *archive_deps,
                             size_t archive_dep_count);
int calynda_build_car_file(const char *car_path,
                           const char *output_path,
                           const TargetDescriptor *target,
                           const CarArchive *archive_deps,
                           size_t archive_dep_count);
int calynda_pack_directory(const char *dir_path, const char *output_path);

#endif
