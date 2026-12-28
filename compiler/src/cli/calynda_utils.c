#define _POSIX_C_SOURCE 200809L

#include "calynda_internal.h"
#include "native_link.h"
#include "support.h"

#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static int calynda_wait_for_child_exit(pid_t child) {
    int status;

    if (waitpid(child, &status, 0) < 0) {
        return -1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }

    return -1;
}

/* Reads a whole file ("-" reads standard input), reporting a failure as a diagnostic. */
char *calynda_read_entire_file(const char *path) {
    const char *problem = NULL;
    char *text = calynda_read_file(path, &problem);

    if (!text) {
        calynda_report_message(path, "error", "%s", problem);
    }
    return text;
}

bool calynda_executable_directory(char *buffer, size_t buffer_size) {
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

bool calynda_write_temp_file(const char *prefix,
                             const char *contents,
                             char *path_buffer,
                             size_t buffer_size) {
    char template_path[512];
    const char *temp_dir;
    FILE *file;
    int fd;
    int written;

    if (!prefix || !contents || !path_buffer || buffer_size == 0) {
        return false;
    }

    temp_dir = getenv("TMPDIR");
    if (!temp_dir || temp_dir[0] == '\0') {
        temp_dir = "/tmp";
    }
    written = snprintf(template_path, sizeof(template_path), "%s/%s-XXXXXX", temp_dir, prefix);
    if (written < 0 || (size_t)written >= sizeof(template_path)) {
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
    if (fputs(contents, file) == EOF || fclose(file) != 0) {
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

int calynda_run_linker(const char *assembly_path,
                       const char *runtime_object_path,
                       const char *output_path,
                       const TargetDescriptor *target,
                       bool is_boot) {
    CalyndaNativeLinkOptions options;

    options.linker_command = target->linker_command;
    options.linker_flags = target->linker_flags;
    options.assembly_path = assembly_path;
    options.runtime_archive_path = runtime_object_path;
    options.output_path = output_path;
    options.is_boot = is_boot;
    options.keep_symbols = calynda_get_global_debug_symbols();
    return calynda_native_link(&options);
}

int calynda_run_child_process(const char *path, char *const argv[]) {
    pid_t child;
    int spawn_error;

    spawn_error = posix_spawn(&child, path, NULL, NULL, argv, environ);
    if (spawn_error != 0) {
        fprintf(stderr, "%s: %s\n", path, strerror(spawn_error));
        return -1;
    }

    return calynda_wait_for_child_exit(child);
}
