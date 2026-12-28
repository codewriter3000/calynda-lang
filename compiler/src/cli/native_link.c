#define _POSIX_C_SOURCE 200809L

#include "native_link.h"

#include <ctype.h>
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static int native_link_wait(pid_t child) {
    int status;

    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

int calynda_native_link(const CalyndaNativeLinkOptions *options) {
    char *argv[20];
    size_t argc = 0;
    pid_t child;
    int spawn_error;

    if (!options || !options->linker_command || !options->assembly_path ||
        !options->runtime_archive_path || !options->output_path) {
        return -1;
    }

    argv[argc++] = (char *)options->linker_command;
    if (options->is_boot) {
        /*
         * Boot images are linked exactly as written: no section garbage
         * collection and no stripping, because freestanding images commonly
         * rely on sections nothing references (vector tables, headers) and
         * are debugged through their symbols.
         */
        argv[argc++] = (char *)"-nostdlib";
        argv[argc++] = (char *)"-static";
    } else {
        if (options->linker_flags && options->linker_flags[0] != '\0') {
            argv[argc++] = (char *)options->linker_flags;
        }
        argv[argc++] = (char *)"-pthread";
        /* The runtime is built one function per section; drop what the
         * program does not reach. */
        argv[argc++] = (char *)"-Wl,--gc-sections";
        if (!options->keep_symbols) {
            argv[argc++] = (char *)"-s";
        }
    }
    argv[argc++] = (char *)"-x";
    argv[argc++] = (char *)"assembler";
    argv[argc++] = (char *)options->assembly_path;
    argv[argc++] = (char *)"-x";
    argv[argc++] = (char *)"none";
    argv[argc++] = (char *)options->runtime_archive_path;
    argv[argc++] = (char *)"-o";
    argv[argc++] = (char *)options->output_path;
    argv[argc] = NULL;

    spawn_error = posix_spawnp(&child, argv[0], NULL, NULL, argv, environ);
    if (spawn_error != 0) {
        fprintf(stderr, "%s: %s\n", argv[0], strerror(spawn_error));
        return -1;
    }
    return native_link_wait(child);
}

/* Symbols exported by runtime_boot.c. `make boot-exports-check` compares
 * this list with the built archive. */
static const char *const BOOT_RUNTIME_EXPORTS[] = {
    "__calynda_addr",
    "__calynda_deref",
    "__calynda_deref_sized",
    "__calynda_mmio_deref",
    "__calynda_mmio_deref_sized",
    "__calynda_mmio_store",
    "__calynda_mmio_store_sized",
    "__calynda_offset",
    "__calynda_offset_stride",
    "__calynda_store",
    "__calynda_store_sized",
    "__calynda_rt_array_car",
    "__calynda_rt_array_cdr",
    "__calynda_rt_array_literal",
    "__calynda_rt_cache_clean",
    "__calynda_rt_cache_final",
    "__calynda_rt_division_by_zero",
    "__calynda_rt_fence",
    "__calynda_rt_index_load",
    "__calynda_rt_member_load",
    "__calynda_rt_store_index",
    "__calynda_rt_string_cdr",
    "__calynda_rt_string_equals"
};

static const struct {
    const char *prefix;
    const char *feature;
} BOOT_MISSING_FEATURES[] = {
    { "__calynda_rt_stdlib_",       "io.stdlib.print / io.stdlib.input (there is no console)" },
    { "__calynda_rt_template_build", "template literals and string concatenation" },
    { "__calynda_rt_closure_new",   "closures and first-class functions" },
    { "__calynda_rt_cell_",         "closures that capture variables" },
    { "__calynda_rt_call_callable", "calls through function values" },
    { "__calynda_rt_throw",         "throw" },
    { "__calynda_rt_union_",        "unions" },
    { "__calynda_rt_hetero_array_", "arr<?> values" },
    { "__calynda_rt_thread_",       "threads" },
    { "__calynda_rt_mutex_",        "mutexes" },
    { "__calynda_rt_future_",       "futures" },
    { "__calynda_rt_atomic_",       "atomics" },
    { "__calynda_rt_cast_value",    "casts that convert at run time (for example to string)" },
    { "__calynda_rt_store_member",  "member assignment" },
    { "__calynda_typeof",           "typeof" },
    { "__calynda_is",               "isint / isstring / other type queries" },
    { "__calynda_pkg_",             "an imported package used as a value" },
    { "__calynda_stackalloc",       "stackalloc (it is backed by the heap, and there is none; use a fixed address)" },
    { "__calynda_",                 "a hosted runtime helper" },
    { "malloc",                     "malloc (there is no heap; use a fixed address)" },
    { "calloc",                     "calloc (there is no heap; use a fixed address)" },
    { "realloc",                    "realloc (there is no heap)" },
    { "free",                       "free (there is no heap)" }
};

static bool boot_symbol_is_defined(const char *assembly, const char *symbol, size_t length) {
    const char *cursor = assembly;
    size_t i;

    for (i = 0; i < sizeof(BOOT_RUNTIME_EXPORTS) / sizeof(BOOT_RUNTIME_EXPORTS[0]); i++) {
        if (strlen(BOOT_RUNTIME_EXPORTS[i]) == length &&
            strncmp(BOOT_RUNTIME_EXPORTS[i], symbol, length) == 0) {
            return true;
        }
    }
    /* A label definition: the symbol at the start of a line, then ':'. */
    while ((cursor = strstr(cursor, symbol)) != NULL) {
        if ((cursor == assembly || cursor[-1] == '\n') &&
            strncmp(cursor, symbol, length) == 0 && cursor[length] == ':') {
            return true;
        }
        cursor++;
    }
    return false;
}

static void boot_report(CalyndaBootReportFn report, void *context,
                        const char *kind, const char *format, ...) {
    char message[512];
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);
    report(context, kind, message);
}

static void boot_report_to_stderr(void *context, const char *kind, const char *message) {
    const char *source_path = context;

    fprintf(stderr, "%s: %s: %s\n", source_path ? source_path : "<input>", kind, message);
}

bool calynda_native_boot_preflight(const char *source_path, const char *assembly) {
    return calynda_native_boot_preflight_report(assembly, boot_report_to_stderr,
                                                (void *)source_path);
}

bool calynda_native_boot_preflight_report(const char *assembly,
                                          CalyndaBootReportFn report,
                                          void *context) {
    static const char *const reference_prefixes[] = { "call ", "bl ", ".quad " };
    char reported[32][96];
    size_t reported_count = 0;
    const char *line = assembly;

    if (!assembly || !report) {
        return true;
    }
    if (strstr(assembly, ".section .tdata") != NULL) {
        boot_report(report, context, "error",
                    "boot code declares a thread_local binding, which needs an operating system's threads. Use an ordinary top-level binding.");
        return false;
    }
    while (line && *line != '\0') {
        const char *end = strchr(line, '\n');
        const char *text = line;
        size_t p;

        while (*text == ' ' || *text == '\t') {
            text++;
        }
        for (p = 0; p < sizeof(reference_prefixes) / sizeof(reference_prefixes[0]); p++) {
            size_t prefix_length = strlen(reference_prefixes[p]);
            const char *symbol;
            size_t length = 0;
            size_t r;
            bool already_reported = false;
            char name[96];

            if (strncmp(text, reference_prefixes[p], prefix_length) != 0) {
                continue;
            }
            symbol = text + prefix_length;
            while (*symbol == ' ') {
                symbol++;
            }
            if (!(isalpha((unsigned char)*symbol) || *symbol == '_')) {
                break; /* a number, register or local label */
            }
            while (isalnum((unsigned char)symbol[length]) || symbol[length] == '_') {
                length++;
            }
            if (length == 0 || length >= sizeof(name)) {
                break;
            }
            memcpy(name, symbol, length);
            name[length] = '\0';
            if (boot_symbol_is_defined(assembly, name, length)) {
                break;
            }
            for (r = 0; r < reported_count; r++) {
                if (strcmp(reported[r], name) == 0) {
                    already_reported = true;
                }
            }
            if (!already_reported && reported_count < sizeof(reported) / sizeof(reported[0])) {
                const char *feature = "a symbol";
                size_t f;

                for (f = 0; f < sizeof(BOOT_MISSING_FEATURES) / sizeof(BOOT_MISSING_FEATURES[0]); f++) {
                    if (strncmp(name, BOOT_MISSING_FEATURES[f].prefix,
                                strlen(BOOT_MISSING_FEATURES[f].prefix)) == 0) {
                        feature = BOOT_MISSING_FEATURES[f].feature;
                        break;
                    }
                }
                boot_report(report, context, "error",
                            "boot code uses %s, which the freestanding runtime does not provide (needs '%s').",
                            feature, name);
                strcpy(reported[reported_count++], name);
            }
            break;
        }
        line = end ? end + 1 : NULL;
    }

    if (reported_count > 0) {
        boot_report(report, context, "note",
                    "boot programs can use integers, floats, bool, char, strings, typed arrays, memory through ptr<T> and mmio<T> at addresses you choose, inline asm and direct function calls. To supply the missing pieces yourself, emit assembly with 'calynda asm' and link it against your own runtime.");
        return false;
    }
    return true;
}
