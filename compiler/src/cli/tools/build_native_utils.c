#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "native_link.h"
#include "support.h"

static const char *bn_diag_find_line(const char *source, int target_line) {
    int cur = 1;
    if (target_line <= 0 || !source) return NULL;
    while (*source) {
        if (cur == target_line) return source;
        if (*source++ == '\n') cur++;
    }
    return (cur == target_line) ? source : NULL;
}

void build_native_print_diagnostic(const char *path, const char *source,
                                    int line, int col_start, int col_end,
                                    const char *kind, const char *message) {
    const char *line_ptr;
    int line_len, gutter, i;

    if (line > 0 && col_start > 0) {
        fprintf(stderr, "%s:%d:%d: %s: %s\n",
                path ? path : "?", line, col_start, kind, message);
    } else if (line > 0) {
        fprintf(stderr, "%s:%d: %s: %s\n",
                path ? path : "?", line, kind, message);
    } else {
        fprintf(stderr, "%s: %s: %s\n",
                path ? path : "?", kind, message);
    }

    if (!source || line <= 0) return;

    gutter = 1;
    for (i = line; i >= 10; i /= 10) gutter++;

    if (line > 1) {
        line_ptr = bn_diag_find_line(source, line - 1);
        if (line_ptr) {
            line_len = 0;
            while (line_ptr[line_len] && line_ptr[line_len] != '\n') line_len++;
            fprintf(stderr, " %*d | %.*s\n", gutter, line - 1, line_len, line_ptr);
        }
    }

    line_ptr = bn_diag_find_line(source, line);
    if (!line_ptr) return;
    line_len = 0;
    while (line_ptr[line_len] && line_ptr[line_len] != '\n') line_len++;
    fprintf(stderr, " %*d | %.*s\n", gutter, line, line_len, line_ptr);

    if (col_start > 0) {
        int cs = col_start;
        int ce = (col_end >= col_start && col_end > 0) ? col_end : col_start;
        int carets = ce - cs + 1;
        if (carets < 1) carets = 1;
        fprintf(stderr, " %*s | ", gutter, "");
        for (i = 1; i < cs; i++) fputc(' ', stderr);
        for (i = 0; i < carets; i++) fputc('^', stderr);
        fputc('\n', stderr);
    }
}

bool build_native_executable_directory(char *buffer, size_t buffer_size) {
    ssize_t written;
    char *slash;

    if (!buffer || buffer_size == 0) {
        return false;
    }

    written = readlink("/proc/self/exe", buffer, buffer_size - 1);
    if (written < 0 || (size_t)written >= buffer_size) {
        return false;
    }
    buffer[written] = '\0';

    slash = strrchr(buffer, '/');
    if (!slash) {
        return false;
    }
    *slash = '\0';
    return true;
}

bool build_native_write_temp_assembly(const char *assembly, char *path_buffer, size_t buffer_size) {
    char template_path[512];
    const char *temp_dir = getenv("TMPDIR");
    FILE *file;
    int fd;

    if (!assembly || !path_buffer || buffer_size == 0) {
        return false;
    }
    if (!temp_dir || temp_dir[0] == '\0') {
        temp_dir = "/tmp";
    }
    if (snprintf(template_path, sizeof(template_path), "%s/calynda-native-XXXXXX", temp_dir) >=
        (int)sizeof(template_path)) {
        return false;
    }

    fd = mkstemp(template_path);
    if (fd < 0) {
        return false;
    }

    file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        unlink(template_path);
        return false;
    }
    if (fputs(assembly, file) == EOF || fclose(file) != 0) {
        unlink(template_path);
        return false;
    }

    if (strlen(template_path) + 1 > buffer_size) {
        unlink(template_path);
        return false;
    }

    memcpy(path_buffer, template_path, strlen(template_path) + 1);
    return true;
}

int build_native_run_linker(const char *assembly_path,
                            const char *runtime_object_path,
                            const char *output_path,
                            bool is_boot) {
    CalyndaNativeLinkOptions options;

    /* Same driver, flags and default runtime as `calynda build`. */
    options.linker_command = "gcc";
    options.linker_flags = "-no-pie";
    options.assembly_path = assembly_path;
    options.runtime_archive_path = runtime_object_path;
    options.output_path = output_path;
    options.is_boot = is_boot;
    options.keep_symbols = false;
    return calynda_native_link(&options);
}
