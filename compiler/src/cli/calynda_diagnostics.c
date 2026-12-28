#include "calynda_internal.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/*
 * Every diagnostic the CLI reports passes through this file. Normally a
 * diagnostic is printed to stderr with the source line under it. While
 * capture is on (`calynda check --json`), diagnostics are collected instead
 * and written as JSON by calynda_diagnostics_write_json.
 */

typedef struct {
    char *path;
    char *kind;
    char *message;
    int   line;
    int   column;
    int   end_column;
    bool  has_related;
    int   related_line;
    int   related_column;
} CapturedDiagnostic;

static bool g_capture = false;
static CapturedDiagnostic *g_captured = NULL;
static size_t g_captured_count = 0;
static size_t g_captured_capacity = 0;

static char *diag_copy(const char *text) {
    size_t length = text ? strlen(text) : 0;
    char *copy = malloc(length + 1);

    if (copy) {
        memcpy(copy, text ? text : "", length);
        copy[length] = '\0';
    }
    return copy;
}

static void diag_capture(const char *path, const char *kind, const char *message,
                         int line, int column, int end_column) {
    CapturedDiagnostic *entry;

    if (g_captured_count == g_captured_capacity) {
        size_t capacity = g_captured_capacity ? g_captured_capacity * 2 : 8;
        CapturedDiagnostic *grown = realloc(g_captured, capacity * sizeof(*grown));

        if (!grown) {
            return;
        }
        g_captured = grown;
        g_captured_capacity = capacity;
    }
    entry = &g_captured[g_captured_count++];
    memset(entry, 0, sizeof(*entry));
    entry->path = diag_copy(path);
    entry->kind = diag_copy(kind);
    entry->message = diag_copy(message);
    entry->line = line;
    entry->column = column;
    entry->end_column = end_column;
}

void calynda_diagnostics_capture(bool enabled) {
    g_capture = enabled;
}

void calynda_diagnostics_reset(void) {
    size_t i;

    for (i = 0; i < g_captured_count; i++) {
        free(g_captured[i].path);
        free(g_captured[i].kind);
        free(g_captured[i].message);
    }
    free(g_captured);
    g_captured = NULL;
    g_captured_count = 0;
    g_captured_capacity = 0;
}

/* "type error" is an error from the type stage; "warning" has no stage. */
static const char *diag_severity(const char *kind) {
    const char *space = kind ? strrchr(kind, ' ') : NULL;
    const char *word = space ? space + 1 : (kind ? kind : "error");

    if (strcmp(word, "warning") == 0 || strcmp(word, "advisory") == 0 ||
        strcmp(word, "note") == 0) {
        return word;
    }
    return "error";
}

size_t calynda_diagnostics_error_count(void) {
    size_t i;
    size_t count = 0;

    for (i = 0; i < g_captured_count; i++) {
        if (strcmp(diag_severity(g_captured[i].kind), "error") == 0) {
            count++;
        }
    }
    return count;
}

void calynda_json_write_string(FILE *out, const char *text) {
    const unsigned char *cursor = (const unsigned char *)(text ? text : "");

    fputc('"', out);
    for (; *cursor != '\0'; cursor++) {
        switch (*cursor) {
        case '"':  fputs("\\\"", out); break;
        case '\\': fputs("\\\\", out); break;
        case '\n': fputs("\\n", out); break;
        case '\r': fputs("\\r", out); break;
        case '\t': fputs("\\t", out); break;
        default:
            if (*cursor < 0x20) {
                fprintf(out, "\\u%04x", *cursor);
            } else {
                fputc(*cursor, out);
            }
        }
    }
    fputc('"', out);
}

void calynda_diagnostics_write_json(FILE *out) {
    size_t i;

    fputc('[', out);
    for (i = 0; i < g_captured_count; i++) {
        const CapturedDiagnostic *entry = &g_captured[i];
        const char *severity = diag_severity(entry->kind);
        const char *space = strrchr(entry->kind, ' ');
        char stage[32] = "";

        if (space) {
            size_t length = (size_t)(space - entry->kind);
            size_t c;

            if (length >= sizeof(stage)) {
                length = sizeof(stage) - 1;
            }
            for (c = 0; c < length; c++) {
                char ch = entry->kind[c];

                stage[c] = (ch >= 'A' && ch <= 'Z') ? (char)(ch - 'A' + 'a') : ch;
            }
            stage[length] = '\0';
        }
        fputs(i == 0 ? "\n    {" : ",\n    {", out);
        fputs("\"severity\": ", out);
        calynda_json_write_string(out, severity);
        if (stage[0] != '\0') {
            fputs(", \"stage\": ", out);
            calynda_json_write_string(out, stage);
        }
        fputs(", \"message\": ", out);
        calynda_json_write_string(out, entry->message);
        if (entry->line > 0) {
            int end_column = entry->end_column >= entry->column ? entry->end_column
                                                                : entry->column;

            fprintf(out, ", \"line\": %d", entry->line);
            if (entry->column > 0) {
                fprintf(out, ", \"column\": %d, \"endColumn\": %d", entry->column, end_column);
            }
        }
        if (entry->has_related) {
            fprintf(out, ", \"related\": {\"line\": %d, \"column\": %d}",
                    entry->related_line, entry->related_column);
        }
        fputc('}', out);
    }
    fputs(g_captured_count > 0 ? "\n  ]" : "]", out);
}

/* Returns a pointer into `source` at the start of line `target_line` (1-based).
 * Returns NULL if the line does not exist. */
static const char *diag_find_line(const char *source, int target_line) {
    int current = 1;

    if (target_line <= 0 || !source) {
        return NULL;
    }
    while (*source) {
        if (current == target_line) {
            return source;
        }
        if (*source++ == '\n') {
            current++;
        }
    }
    return (current == target_line) ? source : NULL;
}

static void diag_print_source_line(const char *source, int line, int gutter) {
    const char *text = diag_find_line(source, line);
    int length = 0;

    if (!text) {
        return;
    }
    while (text[length] && text[length] != '\n') {
        length++;
    }
    fprintf(stderr, " %*d | %.*s\n", gutter, line, length, text);
}

void calynda_print_diagnostic(const char *path, const char *source,
                              int line, int col_start, int col_end,
                              const char *kind, const char *message) {
    int gutter;
    int i;

    if (g_capture) {
        diag_capture(path, kind, message, line, col_start, col_end);
        return;
    }

    /* Header: path:line:col: kind: message */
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
    if (!source || line <= 0 || !diag_find_line(source, line)) {
        return;
    }

    /* Gutter width = number of digits in the error line number. */
    gutter = 1;
    for (i = line; i >= 10; i /= 10) {
        gutter++;
    }
    if (line > 1) {
        diag_print_source_line(source, line - 1, gutter);
    }
    diag_print_source_line(source, line, gutter);

    /* Caret underline */
    if (col_start > 0) {
        int carets = (col_end >= col_start ? col_end : col_start) - col_start + 1;

        fprintf(stderr, " %*s | ", gutter, "");
        for (i = 1; i < col_start; i++) {
            fputc(' ', stderr);
        }
        for (i = 0; i < carets; i++) {
            fputc('^', stderr);
        }
        fputc('\n', stderr);
    }
}

void calynda_print_related_location(int line, int column) {
    if (g_capture) {
        if (g_captured_count > 0) {
            CapturedDiagnostic *entry = &g_captured[g_captured_count - 1];

            entry->has_related = true;
            entry->related_line = line;
            entry->related_column = column;
        }
        return;
    }
    fprintf(stderr, "   note: related location at %d:%d.\n", line, column);
}

void calynda_report_message(const char *path, const char *kind, const char *format, ...) {
    char message[1024];
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);

    if (g_capture) {
        diag_capture(path, kind, message, 0, 0, 0);
        return;
    }
    fprintf(stderr, "%s: %s: %s\n", path ? path : "?", kind, message);
}
