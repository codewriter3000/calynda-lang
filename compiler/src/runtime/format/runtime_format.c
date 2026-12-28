#include "runtime_internal.h"

#include <stdarg.h>

CalyndaRtWord rt_word_from_signed(long long value) {
    return (CalyndaRtWord)(int64_t)value;
}

long long rt_signed_from_word(CalyndaRtWord value) {
    return (long long)(int64_t)value;
}

bool rt_is_runtime_string_word(CalyndaRtWord word) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(word);

    return header && header->kind == CALYNDA_RT_OBJECT_STRING;
}

bool rt_type_tag_is_scalar(CalyndaRtTypeTag tag) {
    return calynda_type_tag_is_scalar(tag);
}

/* Encodes one Unicode code point as UTF-8. Returns the byte count. */
static size_t rt_encode_utf8(uint32_t code_point, char out[5]) {
    size_t count;

    if (code_point < 0x80) {
        out[0] = (char)code_point;
        count = 1;
    } else if (code_point < 0x800) {
        out[0] = (char)(0xC0 | (code_point >> 6));
        out[1] = (char)(0x80 | (code_point & 0x3F));
        count = 2;
    } else if (code_point < 0x10000) {
        out[0] = (char)(0xE0 | (code_point >> 12));
        out[1] = (char)(0x80 | ((code_point >> 6) & 0x3F));
        out[2] = (char)(0x80 | (code_point & 0x3F));
        count = 3;
    } else {
        out[0] = (char)(0xF0 | ((code_point >> 18) & 0x07));
        out[1] = (char)(0x80 | ((code_point >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((code_point >> 6) & 0x3F));
        out[3] = (char)(0x80 | (code_point & 0x3F));
        count = 4;
    }
    out[count] = '\0';
    return count;
}

/* ------------------------------------------------------------------------- */
/* Growable text. Formatting never truncates: every caller that builds a     */
/* string from values appends to one of these.                               */
/* ------------------------------------------------------------------------- */

void rt_text_free(RtText *text) {
    if (text) {
        free(text->data);
        text->data = NULL;
        text->length = 0;
        text->capacity = 0;
    }
}

bool rt_text_append(RtText *text, const char *bytes, size_t length) {
    if (!text ||
        !rt_reserve_items((void **)&text->data, &text->capacity,
                          text->length + length + 1, sizeof(*text->data))) {
        return false;
    }
    if (length > 0 && bytes) {
        memcpy(text->data + text->length, bytes, length);
        text->length += length;
    }
    text->data[text->length] = '\0';
    return true;
}

bool rt_text_append_cstr(RtText *text, const char *bytes) {
    return rt_text_append(text, bytes, bytes ? strlen(bytes) : 0);
}

static bool rt_text_appendf(RtText *text, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

/* For short pieces only (numbers, fixed labels). */
static bool rt_text_appendf(RtText *text, const char *format, ...) {
    char piece[96];
    va_list args;
    int written;

    va_start(args, format);
    written = vsnprintf(piece, sizeof(piece), format, args);
    va_end(args);
    if (written < 0) {
        return false;
    }
    return rt_text_append(text, piece,
                          (size_t)written < sizeof(piece) ? (size_t)written : sizeof(piece) - 1);
}

/* Nesting deeper than this prints as "[...]" so a self-referencing array
 * cannot recurse without bound. */
#define RT_FORMAT_MAX_DEPTH 32

static bool rt_text_append_word_depth(RtText *text, CalyndaRtWord word, int depth);
static bool rt_text_append_typed_depth(RtText *text, CalyndaRtWord word,
                                       CalyndaRtTypeTag tag, int depth);

static bool rt_text_append_elements(RtText *text,
                                    const CalyndaRtWord *elements,
                                    size_t count,
                                    const CalyndaRtTypeTag *tags,
                                    size_t tag_count,
                                    CalyndaRtTypeTag shared_tag,
                                    int depth) {
    size_t i;

    if (depth >= RT_FORMAT_MAX_DEPTH) {
        return rt_text_append_cstr(text, "[...]");
    }
    if (!rt_text_append_cstr(text, "[")) {
        return false;
    }
    for (i = 0; i < count; i++) {
        CalyndaRtTypeTag tag = (tags && i < tag_count) ? tags[i] : shared_tag;

        if ((i > 0 && !rt_text_append_cstr(text, ", ")) ||
            !rt_text_append_typed_depth(text, elements[i], tag, depth + 1)) {
            return false;
        }
    }
    return rt_text_append_cstr(text, "]");
}

/* Formats an object, or a word whose type is not known statically. */
static bool rt_text_append_word_depth(RtText *text, CalyndaRtWord word, int depth) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(word);

    if (!header) {
        return rt_text_appendf(text, "%lld", rt_signed_from_word(word));
    }

    switch ((CalyndaRtObjectKind)header->kind) {
    case CALYNDA_RT_OBJECT_STRING: {
        const CalyndaRtString *string = (const CalyndaRtString *)(const void *)header;

        return rt_text_append(text, string->bytes, string->length);
    }
    case CALYNDA_RT_OBJECT_ARRAY: {
        const CalyndaRtArray *array = (const CalyndaRtArray *)(const void *)header;

        return rt_text_append_elements(text, array->elements, array->count, NULL, 0,
                                       (CalyndaRtTypeTag)array->element_tag, depth);
    }
    case CALYNDA_RT_OBJECT_HETERO_ARRAY: {
        const CalyndaRtHeteroArray *array = (const CalyndaRtHeteroArray *)(const void *)header;

        return rt_text_append_elements(
            text, array->elements, array->count,
            array->type_desc ? array->type_desc->variant_payload_tags : NULL,
            array->type_desc ? array->type_desc->variant_count : 0,
            CALYNDA_RT_TYPE_RAW_WORD, depth);
    }
    case CALYNDA_RT_OBJECT_CLOSURE:
        return rt_text_append_cstr(text, "<function>");
    case CALYNDA_RT_OBJECT_PACKAGE:
        return rt_text_append_cstr(text, "<package:") &&
               rt_text_append_cstr(text, ((const CalyndaRtPackage *)(const void *)header)->name) &&
               rt_text_append_cstr(text, ">");
    case CALYNDA_RT_OBJECT_EXTERN_CALLABLE:
        return rt_text_append_cstr(text, "<extern:") &&
               rt_text_append_cstr(text,
                                   ((const CalyndaRtExternCallable *)(const void *)header)->name) &&
               rt_text_append_cstr(text, ">");
    case CALYNDA_RT_OBJECT_UNION: {
        const CalyndaRtUnion *u = (const CalyndaRtUnion *)(const void *)header;
        const char *variant_name = "?";

        if (u->type_desc && u->tag < u->type_desc->variant_count) {
            variant_name = u->type_desc->variant_names[u->tag];
        }
        return rt_text_append_cstr(text, "<") &&
               rt_text_append_cstr(text, u->type_desc ? u->type_desc->name : "union") &&
               rt_text_append_cstr(text, "::") &&
               rt_text_append_cstr(text, variant_name) &&
               rt_text_append_cstr(text, ">");
    }
    case CALYNDA_RT_OBJECT_THREAD:
        return rt_text_append_cstr(text, "<thread>");
    case CALYNDA_RT_OBJECT_MUTEX:
        return rt_text_append_cstr(text, "<mutex>");
    case CALYNDA_RT_OBJECT_FUTURE:
        return rt_text_append_cstr(text, "<future>");
    case CALYNDA_RT_OBJECT_ATOMIC:
        return rt_text_append_cstr(text, "<atomic>");
    case CALYNDA_RT_OBJECT_BOX: {
        const CalyndaRtBox *box = (const CalyndaRtBox *)(const void *)header;

        return rt_text_append_typed_depth(text, box->payload,
                                          (CalyndaRtTypeTag)box->type_tag, depth);
    }
    }

    return false;
}

/*
 * Writes a float with the fewest digits that read back as the same value,
 * and always as a float: 2.0 prints as "2.0", not "2".
 */
static bool rt_text_append_float(RtText *text, double value, bool single_precision) {
    char buffer[64];
    int digits;

    if (value != value) {
        return rt_text_append_cstr(text, "nan");
    }
    if (value - value != 0.0) {
        return rt_text_append_cstr(text, value < 0.0 ? "-inf" : "inf");
    }
    for (digits = single_precision ? 6 : 15; digits <= (single_precision ? 9 : 17); digits++) {
        snprintf(buffer, sizeof(buffer), "%.*g", digits, value);
        if (single_precision ? (double)strtof(buffer, NULL) == value
                             : strtod(buffer, NULL) == value) {
            break;
        }
    }
    if (!strpbrk(buffer, ".eE")) {
        strcat(buffer, ".0");
    }
    return rt_text_append_cstr(text, buffer);
}

/* Formats a word of known static type. A scalar is never inspected as a
 * pointer. */
static bool rt_text_append_typed_depth(RtText *text,
                                       CalyndaRtWord word,
                                       CalyndaRtTypeTag tag,
                                       int depth) {
    switch (tag) {
    case CALYNDA_RT_TYPE_VOID:
        return rt_text_append_cstr(text, "void");
    case CALYNDA_RT_TYPE_BOOL:
        return rt_text_append_cstr(text, word != 0 ? "true" : "false");
    case CALYNDA_RT_TYPE_INT8:
    case CALYNDA_RT_TYPE_INT16:
    case CALYNDA_RT_TYPE_INT32:
    case CALYNDA_RT_TYPE_INT64:
        return rt_text_appendf(text, "%lld", rt_signed_from_word(word));
    case CALYNDA_RT_TYPE_UINT8:
    case CALYNDA_RT_TYPE_UINT16:
    case CALYNDA_RT_TYPE_UINT32:
    case CALYNDA_RT_TYPE_UINT64:
        return rt_text_appendf(text, "%llu", (unsigned long long)word);
    case CALYNDA_RT_TYPE_CHAR: {
        char encoded[5];
        size_t count = rt_encode_utf8((uint32_t)word, encoded);

        return rt_text_append(text, encoded, count);
    }
    case CALYNDA_RT_TYPE_FLOAT32:
        return rt_text_append_float(text, rt_double_from_word(word), true);
    case CALYNDA_RT_TYPE_FLOAT64:
        return rt_text_append_float(text, rt_double_from_word(word), false);
    case CALYNDA_RT_TYPE_STRING:
    case CALYNDA_RT_TYPE_ARRAY:
    case CALYNDA_RT_TYPE_CLOSURE:
    case CALYNDA_RT_TYPE_UNION:
    case CALYNDA_RT_TYPE_HETERO_ARRAY:
        if (word == 0) {
            return rt_text_append_cstr(text, "null");
        }
        return rt_text_append_word_depth(text, word, depth);
    case CALYNDA_RT_TYPE_EXTERNAL:
    case CALYNDA_RT_TYPE_RAW_WORD:
        /* No static type: fall back to inspecting the word. */
        return rt_text_append_word_depth(text, word, depth);
    }
    return false;
}

bool rt_text_append_word(RtText *text, CalyndaRtWord word) {
    return rt_text_append_word_depth(text, word, 0);
}

bool rt_text_append_typed(RtText *text, CalyndaRtWord word, CalyndaRtTypeTag tag) {
    return rt_text_append_typed_depth(text, word, tag, 0);
}

/* Fixed-buffer forms, for diagnostics and the public API. These truncate. */
static bool rt_text_copy_out(RtText *text, bool ok, char *buffer, size_t buffer_size) {
    if (ok) {
        ok = snprintf(buffer, buffer_size, "%s", text->data ? text->data : "") >= 0;
    }
    rt_text_free(text);
    return ok;
}

bool rt_format_word_internal(CalyndaRtWord word, char *buffer, size_t buffer_size) {
    RtText text = {0};

    if (!buffer || buffer_size == 0) {
        return false;
    }
    return rt_text_copy_out(&text, rt_text_append_word(&text, word), buffer, buffer_size);
}

bool rt_format_typed_word(CalyndaRtWord word,
                          CalyndaRtTypeTag tag,
                          char *buffer,
                          size_t buffer_size) {
    RtText text = {0};

    if (!buffer || buffer_size == 0) {
        return false;
    }
    return rt_text_copy_out(&text, rt_text_append_typed(&text, word, tag), buffer, buffer_size);
}

bool calynda_rt_format_word(CalyndaRtWord word, char *buffer, size_t buffer_size) {
    return rt_format_word_internal(word, buffer, buffer_size);
}

/* Writes the formatted value to `out`, without a length limit. */
bool rt_write_word(FILE *out, CalyndaRtWord word) {
    RtText text = {0};
    bool ok = rt_text_append_word(&text, word);

    if (ok && text.length > 0) {
        ok = fwrite(text.data, 1, text.length, out) == text.length;
    }
    rt_text_free(&text);
    return ok;
}

/* Reads one line from standard input, of any length, without its newline. */
CalyndaRtWord rt_read_input_line(void) {
    RtText text = {0};
    char chunk[256];
    CalyndaRtString *string;

    while (fgets(chunk, sizeof(chunk), stdin)) {
        size_t length = strlen(chunk);
        bool complete = length > 0 && chunk[length - 1] == '\n';

        if (complete) {
            length--;
        }
        if (!rt_text_append(&text, chunk, length)) {
            rt_text_free(&text);
            rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM, "runtime: out of memory while reading input\n");
        }
        if (complete) {
            break;
        }
    }
    string = rt_new_string_object(text.data ? text.data : "", text.length);
    rt_text_free(&text);
    if (!string) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM, "runtime: out of memory while reading input\n");
    }
    return rt_make_object_word(string);
}

const char *calynda_rt_string_bytes(CalyndaRtWord word) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(word);

    if (!header || header->kind != CALYNDA_RT_OBJECT_STRING) {
        return NULL;
    }

    return ((const CalyndaRtString *)(const void *)header)->bytes;
}

size_t calynda_rt_array_length(CalyndaRtWord word) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(word);

    if (!header || header->kind != CALYNDA_RT_OBJECT_ARRAY) {
        return 0;
    }

    return ((const CalyndaRtArray *)(const void *)header)->count;
}

static const char *extern_callable_name(CalyndaRtExternCallableKind kind) {
    switch (kind) {
    case CALYNDA_RT_EXTERN_CALL_STDOUT_PRINT:
        return "print";
    case CALYNDA_RT_EXTERN_CALL_STDIN_INPUT:
        return "input";
    }

    return "unknown";
}

CalyndaRtWord rt_dispatch_extern_callable(const CalyndaRtExternCallable *callable,
                                          size_t argument_count,
                                          const CalyndaRtWord *arguments) {
    if (!callable) {
        fprintf(stderr, "runtime: missing extern callable dispatch target\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    switch (callable->kind) {
    case CALYNDA_RT_EXTERN_CALL_STDOUT_PRINT:
        if (argument_count > 0 && !rt_write_word(stdout, arguments[0])) {
            fputs("<unformattable>", stdout);
        }
        putchar('\n');
        return 0;
    case CALYNDA_RT_EXTERN_CALL_STDIN_INPUT:
        if (argument_count > 0) {
            rt_write_word(stdout, arguments[0]);
            fflush(stdout);
        }
        return rt_read_input_line();
    }

    fprintf(stderr,
            "runtime: unsupported extern callable %s\n",
            extern_callable_name(callable->kind));
    rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
}

CalyndaRtWord __calynda_rt_template_build(size_t part_count,
                                          const CalyndaRtTemplatePart *parts) {
    RtText text = {0};
    CalyndaRtString *string_object;
    size_t i;

    if (part_count > 0 && !parts) {
        fprintf(stderr, "runtime: template parts were missing\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    for (i = 0; i < part_count; i++) {
        bool ok;

        if (parts[i].tag == CALYNDA_RT_TEMPLATE_TAG_TEXT) {
            ok = rt_text_append_cstr(&text, (const char *)(uintptr_t)parts[i].payload);
        } else if (parts[i].tag == CALYNDA_RT_TEMPLATE_TAG_VALUE) {
            ok = rt_text_append_word(&text, parts[i].payload);
        } else if (parts[i].tag >= CALYNDA_RT_TEMPLATE_TAG_TYPED_BASE) {
            ok = rt_text_append_typed(
                &text, parts[i].payload,
                (CalyndaRtTypeTag)(parts[i].tag - CALYNDA_RT_TEMPLATE_TAG_TYPED_BASE));
        } else {
            fprintf(stderr, "runtime: unknown template tag (%" PRIu64 ")\n", parts[i].tag);
            rt_text_free(&text);
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
        }
        if (!ok) {
            fprintf(stderr, "runtime: out of memory while building a template\n");
            rt_text_free(&text);
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
        }
    }

    string_object = rt_new_string_object(text.data ? text.data : "", text.length);
    rt_text_free(&text);
    if (!string_object) {
        fprintf(stderr, "runtime: out of memory while boxing template result\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    return rt_make_object_word(string_object);
}
