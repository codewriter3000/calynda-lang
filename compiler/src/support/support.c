#include "support.h"

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool calynda_reserve_items(void **items, size_t *capacity, size_t needed, size_t item_size) {
    size_t new_capacity;
    void *resized;

    if (needed <= *capacity) {
        return true;
    }

    new_capacity = (*capacity == 0) ? 4 : *capacity;
    while (new_capacity < needed) {
        if (new_capacity > SIZE_MAX / 2) {
            new_capacity = needed;
            break;
        }
        new_capacity *= 2;
    }
    if (item_size != 0 && new_capacity > SIZE_MAX / item_size) {
        return false;
    }

    resized = realloc(*items, new_capacity * item_size);
    if (!resized) {
        return false;
    }
    *items = resized;
    *capacity = new_capacity;
    return true;
}

bool calynda_text_reserve(CalyndaText *text, size_t needed) {
    size_t new_capacity;
    char *resized;

    if (needed <= text->capacity) {
        return true;
    }

    new_capacity = (text->capacity == 0) ? 64 : text->capacity;
    while (new_capacity < needed) {
        if (new_capacity > SIZE_MAX / 2) {
            new_capacity = needed;
            break;
        }
        new_capacity *= 2;
    }

    resized = realloc(text->data, new_capacity);
    if (!resized) {
        return false;
    }
    text->data = resized;
    text->capacity = new_capacity;
    return true;
}

bool calynda_text_append_n(CalyndaText *text, const char *piece, size_t length) {
    if (!text || !piece) {
        return false;
    }
    if (!calynda_text_reserve(text, text->length + length + 1)) {
        return false;
    }
    if (length > 0) {
        memcpy(text->data + text->length, piece, length);
    }
    text->length += length;
    text->data[text->length] = '\0';
    return true;
}

bool calynda_text_append(CalyndaText *text, const char *piece) {
    return calynda_text_append_n(text, piece, piece ? strlen(piece) : 0);
}

bool calynda_text_append_char(CalyndaText *text, char value) {
    return calynda_text_append_n(text, &value, 1);
}

bool calynda_text_appendf(CalyndaText *text, const char *format, ...) {
    va_list args;
    va_list copied_args;
    int written;

    if (!text || !format) {
        return false;
    }

    va_start(args, format);
    va_copy(copied_args, args);
    written = vsnprintf(NULL, 0, format, copied_args);
    va_end(copied_args);
    if (written < 0 || !calynda_text_reserve(text, text->length + (size_t)written + 1)) {
        va_end(args);
        return false;
    }

    vsnprintf(text->data + text->length, text->capacity - text->length, format, args);
    text->length += (size_t)written;
    va_end(args);
    return true;
}

bool calynda_text_indent(CalyndaText *text, int levels) {
    int i;

    for (i = 0; i < levels; i++) {
        if (!calynda_text_append(text, "  ")) {
            return false;
        }
    }
    return true;
}

char *calynda_read_file(const char *path, const char **problem) {
    bool from_stdin = strcmp(path, "-") == 0;
    FILE *file = from_stdin ? stdin : fopen(path, "rb");
    CalyndaText text = {0};
    const char *failure = NULL;

    if (!file) {
        if (problem) {
            *problem = strerror(errno);
        }
        return NULL;
    }
    /* Read in pieces: standard input and special files have no size to ask for. */
    for (;;) {
        size_t read_size;

        if (!calynda_text_reserve(&text, text.length + 4096 + 1)) {
            failure = "out of memory while reading file";
            break;
        }
        read_size = fread(text.data + text.length, 1, 4096, file);
        text.length += read_size;
        if (read_size < 4096) {
            break;
        }
    }
    if (!failure && ferror(file)) {
        failure = "failed to read file contents";
    }
    if (!from_stdin) {
        fclose(file);
    }
    if (failure) {
        free(text.data);
        if (problem) {
            *problem = failure;
        }
        return NULL;
    }
    text.data[text.length] = '\0';
    return text.data;
}

char *calynda_read_file_or_complain(const char *path) {
    const char *problem = NULL;
    char *text = calynda_read_file(path, &problem);

    if (!text) {
        fprintf(stderr, "%s: %s\n", path, problem);
    }
    return text;
}
