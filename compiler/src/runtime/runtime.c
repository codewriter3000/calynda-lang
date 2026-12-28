#include "runtime_internal.h"

#include <stdarg.h>

static _Thread_local RtFailureContext *ACTIVE_FAILURE_CONTEXT = NULL;
static atomic_int PROCESS_FAILURE_CODE = 0;
CalyndaRtExternCallable STDOUT_PRINT_CALLABLE = {
    { CALYNDA_RT_OBJECT_MAGIC, CALYNDA_RT_OBJECT_EXTERN_CALLABLE, 0 },
    CALYNDA_RT_EXTERN_CALL_STDOUT_PRINT,
    "print"
};

CalyndaRtExternCallable STDIN_INPUT_CALLABLE = {
    { CALYNDA_RT_OBJECT_MAGIC, CALYNDA_RT_OBJECT_EXTERN_CALLABLE, 0 },
    CALYNDA_RT_EXTERN_CALL_STDIN_INPUT,
    "input"
};

CalyndaRtPackage __calynda_pkg_stdlib = {
    { CALYNDA_RT_OBJECT_MAGIC, CALYNDA_RT_OBJECT_PACKAGE, 0 },
    "stdlib"
};
static char *copy_text_n(const char *text, size_t length);
static const char *rt_require_type_text(CalyndaRtWord word);
static size_t rt_type_text_base_length(const char *type_text);
static bool rt_type_text_base_equals(const char *type_text, const char *expected);
static bool rt_type_text_is_array(const char *type_text);

bool rt_reserve_items(void **items, size_t *capacity, size_t needed, size_t item_size) {
    void *resized;
    size_t new_capacity;
    if (*capacity >= needed) {
        return true;
    }
    new_capacity = (*capacity == 0) ? 8 : *capacity;
    while (new_capacity < needed) {
        new_capacity *= 2;
    }
    resized = realloc(*items, new_capacity * item_size);
    if (!resized) {
        return false;
    }
    *items = resized;
    *capacity = new_capacity;
    return true;
}

void rt_free_managed_object(void *pointer) {
    const CalyndaRtObjectHeader *header = (const CalyndaRtObjectHeader *)pointer;
    const CalyndaRtHeteroArray *hetero_array;
    if (!header || header->magic != CALYNDA_RT_OBJECT_MAGIC) {
        return;
    }
    switch ((CalyndaRtObjectKind)header->kind) {
    case CALYNDA_RT_OBJECT_STRING:
        free(((CalyndaRtString *)pointer)->bytes);
        break;
    case CALYNDA_RT_OBJECT_ARRAY:
        free(((CalyndaRtArray *)pointer)->elements);
        break;
    case CALYNDA_RT_OBJECT_CLOSURE:
        free(((CalyndaRtClosure *)pointer)->captures);
        break;
    case CALYNDA_RT_OBJECT_HETERO_ARRAY:
        hetero_array = (const CalyndaRtHeteroArray *)pointer;
        free(((CalyndaRtHeteroArray *)pointer)->elements);
        if (hetero_array->type_desc) {
            free((CalyndaRtTypeTag *)hetero_array->type_desc->generic_param_tags);
            free((CalyndaRtTypeTag *)hetero_array->type_desc->variant_payload_tags);
            free((CalyndaRtTypeDescriptor *)(uintptr_t)hetero_array->type_desc);
        }
        break;
    case CALYNDA_RT_OBJECT_THREAD:
        if (!((CalyndaRtThread *)pointer)->joined) {
            pthread_join(((CalyndaRtThread *)pointer)->thread, NULL);
            ((CalyndaRtThread *)pointer)->joined = true;
        }
        break;
    case CALYNDA_RT_OBJECT_MUTEX:
        pthread_mutex_destroy(&((CalyndaRtMutex *)pointer)->mutex);
        break;
    case CALYNDA_RT_OBJECT_FUTURE:
        if (!((CalyndaRtFuture *)pointer)->joined) {
            pthread_join(((CalyndaRtFuture *)pointer)->thread, NULL);
            ((CalyndaRtFuture *)pointer)->joined = true;
        }
        break;
    case CALYNDA_RT_OBJECT_ATOMIC:
        /* No extra cleanup needed for atomic objects. */
        break;
    case CALYNDA_RT_OBJECT_PACKAGE:
    case CALYNDA_RT_OBJECT_EXTERN_CALLABLE:
    case CALYNDA_RT_OBJECT_UNION:
    case CALYNDA_RT_OBJECT_BOX:
        break;
    }
    free(pointer);
}

CalyndaRtWord rt_make_object_word(void *pointer) { return (CalyndaRtWord)(uintptr_t)pointer; }

void rt_failure_context_push(RtFailureContext *context) {
    if (!context) {
        return;
    }

    context->exit_code = 0;
    context->previous = ACTIVE_FAILURE_CONTEXT;
    ACTIVE_FAILURE_CONTEXT = context;
}

void rt_failure_context_pop(RtFailureContext *context) {
    if (!context) {
        return;
    }

    ACTIVE_FAILURE_CONTEXT = context->previous;
}

void rt_record_process_failure(int exit_code) {
    int expected = 0;
    int code = exit_code != 0 ? exit_code : CALYNDA_RT_EXIT_RUNTIME_ERROR;

    (void)atomic_compare_exchange_strong(&PROCESS_FAILURE_CODE, &expected, code);
}

int rt_process_failure_code(void) {
    return atomic_load(&PROCESS_FAILURE_CODE);
}

void rt_reset_process_failure(void) {
    atomic_store(&PROCESS_FAILURE_CODE, 0);
}

_Noreturn void rt_fatal_now(int exit_code) {
    int code = exit_code != 0 ? exit_code : CALYNDA_RT_EXIT_RUNTIME_ERROR;

    rt_record_process_failure(code);
    if (ACTIVE_FAILURE_CONTEXT) {
        ACTIVE_FAILURE_CONTEXT->exit_code = code;
        longjmp(ACTIVE_FAILURE_CONTEXT->jump, 1);
    }

    fprintf(stderr, "runtime: fatal error escaped runtime entrypoint\n");
    pthread_exit(NULL);
}

_Noreturn void rt_fatalf(int exit_code, const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    rt_fatal_now(exit_code);
}

static char *copy_text_n(const char *text, size_t length) {
    char *copy = malloc(length + 1);
    if (!copy) {
        return NULL;
    }
    if (length > 0) {
        memcpy(copy, text, length);
    }
    copy[length] = '\0';
    return copy;
}

/* Produces a short human-readable type+value description of `word` into
 * `buffer`. Truncates safely.  Never returns NULL / never calls fatal. */
void rt_describe_word(CalyndaRtWord word, char *buffer, size_t buffer_size) {
    const CalyndaRtObjectHeader *header;

    if (!buffer || buffer_size == 0) return;

    header = calynda_rt_as_object(word);
    if (!header) {
        /* Plain scalar — display as int64 value */
        snprintf(buffer, buffer_size, "int64 %" PRId64, (int64_t)word);
        return;
    }

    switch ((CalyndaRtObjectKind)header->kind) {
    case CALYNDA_RT_OBJECT_STRING: {
        const CalyndaRtString *s = (const CalyndaRtString *)(const void *)header;
        if (s->length <= 32) {
            snprintf(buffer, buffer_size, "string \"%s\"", s->bytes ? s->bytes : "");
        } else {
            snprintf(buffer, buffer_size, "string (length %zu)", s->length);
        }
        break;
    }
    case CALYNDA_RT_OBJECT_ARRAY:
        snprintf(buffer, buffer_size, "array[%zu]",
                 ((const CalyndaRtArray *)(const void *)header)->count);
        break;
    case CALYNDA_RT_OBJECT_CLOSURE:
        snprintf(buffer, buffer_size, "closure");
        break;
    case CALYNDA_RT_OBJECT_EXTERN_CALLABLE:
        snprintf(buffer, buffer_size, "extern-callable \"%s\"",
                 ((const CalyndaRtExternCallable *)(const void *)header)->name);
        break;
    case CALYNDA_RT_OBJECT_PACKAGE:
        snprintf(buffer, buffer_size, "package \"%s\"",
                 ((const CalyndaRtPackage *)(const void *)header)->name);
        break;
    case CALYNDA_RT_OBJECT_UNION: {
        const CalyndaRtUnion *u = (const CalyndaRtUnion *)(const void *)header;
        const char *variant = "?";
        if (u->type_desc && u->tag < u->type_desc->variant_count) {
            variant = u->type_desc->variant_names[u->tag];
        }
        snprintf(buffer, buffer_size, "union %s::%s",
                 u->type_desc ? u->type_desc->name : "?", variant);
        break;
    }
    case CALYNDA_RT_OBJECT_HETERO_ARRAY:
        snprintf(buffer, buffer_size, "hetero-array[%zu]",
                 ((const CalyndaRtHeteroArray *)(const void *)header)->count);
        break;
    case CALYNDA_RT_OBJECT_THREAD:
        snprintf(buffer, buffer_size, "thread");
        break;
    case CALYNDA_RT_OBJECT_MUTEX:
        snprintf(buffer, buffer_size, "mutex");
        break;
    case CALYNDA_RT_OBJECT_FUTURE:
        snprintf(buffer, buffer_size, "future");
        break;
    case CALYNDA_RT_OBJECT_ATOMIC:
        snprintf(buffer, buffer_size, "atomic");
        break;
    case CALYNDA_RT_OBJECT_BOX:
        snprintf(buffer, buffer_size, "%s value",
                 calynda_type_tag_name(
                     (CalyndaRtTypeTag)((const CalyndaRtBox *)(const void *)header)->type_tag));
        break;
    default:
        snprintf(buffer, buffer_size, "unknown-object");
        break;
    }
}

static const char *rt_require_type_text(CalyndaRtWord word) {
    if (!rt_is_runtime_string_word(word)) {
        fprintf(stderr, "runtime: type helper expects a string metadata argument\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    return calynda_rt_string_bytes(word);
}

static size_t rt_type_text_base_length(const char *type_text) {
    size_t length;
    size_t i;

    if (!type_text) {
        return 0;
    }

    length = strlen(type_text);
    while (length >= 2 &&
           type_text[length - 2] == '[' &&
           type_text[length - 1] == ']') {
        length -= 2;
    }

    for (i = 0; i < length; i++) {
        if (type_text[i] == '<') {
            return i;
        }
    }

    return length;
}

static bool rt_type_text_base_equals(const char *type_text, const char *expected) {
    size_t base_length;

    if (!type_text || !expected) {
        return false;
    }

    base_length = rt_type_text_base_length(type_text);
    return strlen(expected) == base_length &&
           strncmp(type_text, expected, base_length) == 0;
}

static bool rt_type_text_is_array(const char *type_text) {
    size_t length;

    if (!type_text) {
        return false;
    }

    length = strlen(type_text);
        return (length >= 2 &&
            type_text[length - 1] == ']' &&
            strchr(type_text, '[') != NULL) ||
           rt_type_text_base_equals(type_text, "arr");
}

CalyndaRtString *rt_new_string_object(const char *bytes, size_t length) {
    CalyndaRtString *string_object;
    char *copied_bytes;
    copied_bytes = copy_text_n(bytes, length);
    if (!copied_bytes) {
        return NULL;
    }
    string_object = rt_alloc_managed(sizeof(*string_object));
    string_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    string_object->header.kind = CALYNDA_RT_OBJECT_STRING;
    string_object->length = length;
    string_object->bytes = copied_bytes;
    return string_object;
}

CalyndaRtArray *rt_new_array_object(size_t element_count,
                                    const CalyndaRtWord *elements,
                                    CalyndaRtTypeTag element_tag) {
    CalyndaRtArray *array_object;
    array_object = rt_alloc_managed(sizeof(*array_object));
    array_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    array_object->header.kind = CALYNDA_RT_OBJECT_ARRAY;
    array_object->count = element_count;
    array_object->element_tag = (uint64_t)element_tag;
    if (element_count > 0) {
        array_object->elements = calloc(element_count, sizeof(*array_object->elements));
        if (!array_object->elements) {
            rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM,
                      "runtime: out of memory allocating array elements\n");
        }
        memcpy(array_object->elements, elements, element_count * sizeof(*elements));
    }
    return array_object;
}

CalyndaRtClosure *rt_new_closure_object(CalyndaRtClosureEntry code_ptr,
                                        size_t capture_count,
                                        const CalyndaRtWord *captures) {
    CalyndaRtClosure *closure_object;
    closure_object = rt_alloc_managed(sizeof(*closure_object));
    closure_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    closure_object->header.kind = CALYNDA_RT_OBJECT_CLOSURE;
    closure_object->entry = code_ptr;
    closure_object->capture_count = capture_count;
    if (capture_count > 0) {
        closure_object->captures = calloc(capture_count, sizeof(*closure_object->captures));
        if (!closure_object->captures) {
            rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM,
                      "runtime: out of memory allocating closure captures\n");
        }
        memcpy(closure_object->captures,
               captures,
               capture_count * sizeof(*closure_object->captures));
    }
    return closure_object;
}

CalyndaRtThread *rt_new_thread_object(void) {
    CalyndaRtThread *thread_object = rt_alloc_managed(sizeof(*thread_object));
    thread_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    thread_object->header.kind = CALYNDA_RT_OBJECT_THREAD;
    return thread_object;
}

CalyndaRtMutex *rt_new_mutex_object(void) {
    CalyndaRtMutex *mutex_object = rt_alloc_managed(sizeof(*mutex_object));
    mutex_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    mutex_object->header.kind = CALYNDA_RT_OBJECT_MUTEX;
    if (pthread_mutex_init(&mutex_object->mutex, NULL) != 0) {
        fprintf(stderr, "runtime: failed to initialise mutex\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }
    return mutex_object;
}

CalyndaRtFuture *rt_new_future_object(CalyndaRtWord callable) {
    CalyndaRtFuture *future_object = rt_alloc_managed(sizeof(*future_object));
    future_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    future_object->header.kind = CALYNDA_RT_OBJECT_FUTURE;
    future_object->callable = callable;
    return future_object;
}

CalyndaRtAtomic *rt_new_atomic_object(void) {
    CalyndaRtAtomic *atomic_object = rt_alloc_managed(sizeof(*atomic_object));
    atomic_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    atomic_object->header.kind = CALYNDA_RT_OBJECT_ATOMIC;
    return atomic_object;
}

/*
 * Type queries. The compiler passes the static type as text. When that type
 * is `external` the value is dynamic and carries its own type, which is what
 * the query reports.
 */
static void rt_effective_type_text(CalyndaRtWord value,
                                   CalyndaRtWord type_text,
                                   char *buffer,
                                   size_t buffer_size) {
    const char *static_text = rt_require_type_text(type_text);

    if (static_text[0] == '\0' || strcmp(static_text, "external") == 0 ||
        strcmp(static_text, "<external>") == 0) {
        rt_dynamic_type_text(value, buffer, buffer_size);
    } else {
        /* An array's length is not part of its type: int32[3] is int32[]. */
        size_t length = 0;

        while (*static_text && length + 3 < buffer_size) {
            if (*static_text == '[') {
                buffer[length++] = '[';
                buffer[length++] = ']';
                while (*static_text && *static_text != ']') {
                    static_text++;
                }
                if (*static_text == ']') {
                    static_text++;
                }
            } else {
                buffer[length++] = *static_text++;
            }
        }
        buffer[length] = '\0';
    }
}

CalyndaRtWord __calynda_typeof(CalyndaRtWord value, CalyndaRtWord type_text) {
    char text[128];

    rt_effective_type_text(value, type_text, text, sizeof(text));
    return calynda_rt_make_string_copy(text);
}

/* True if `text` names exactly one of the given scalar kinds (not an array). */
static bool rt_type_text_has_kind(const char *text, bool want_integer, bool want_float) {
    if (rt_type_text_is_array(text)) {
        return false;
    }
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes)      \
    if (strcmp(text, spelling) == 0) {                                       \
        return (want_integer && (RT_KIND_##kind & RT_KIND_INTEGER_MASK)) ||  \
               (want_float && RT_KIND_##kind == RT_KIND_FLOAT);              \
    }
    enum {
        RT_KIND_SIGNED = 1, RT_KIND_UNSIGNED = 2, RT_KIND_CHAR = 4,
        RT_KIND_FLOAT = 8, RT_KIND_BOOL = 16, RT_KIND_STRING = 32,
        RT_KIND_INTEGER_MASK = RT_KIND_SIGNED | RT_KIND_UNSIGNED | RT_KIND_CHAR
    };
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
    return false;
}

CalyndaRtWord __calynda_isint(CalyndaRtWord value, CalyndaRtWord type_text) {
    char text[128];

    rt_effective_type_text(value, type_text, text, sizeof(text));
    return rt_type_text_has_kind(text, true, false);
}

CalyndaRtWord __calynda_isfloat(CalyndaRtWord value, CalyndaRtWord type_text) {
    char text[128];

    rt_effective_type_text(value, type_text, text, sizeof(text));
    return rt_type_text_has_kind(text, false, true);
}

CalyndaRtWord __calynda_isbool(CalyndaRtWord value, CalyndaRtWord type_text) {
    char text[128];

    rt_effective_type_text(value, type_text, text, sizeof(text));
    return strcmp(text, "bool") == 0;
}

CalyndaRtWord __calynda_isstring(CalyndaRtWord value, CalyndaRtWord type_text) {
    char text[128];

    rt_effective_type_text(value, type_text, text, sizeof(text));
    return strcmp(text, "string") == 0;
}

CalyndaRtWord __calynda_isarray(CalyndaRtWord value, CalyndaRtWord type_text) {
    char text[128];

    rt_effective_type_text(value, type_text, text, sizeof(text));
    return rt_type_text_is_array(text);
}

CalyndaRtWord __calynda_issametype(CalyndaRtWord left_value,
                                   CalyndaRtWord left_type_text,
                                   CalyndaRtWord right_value,
                                   CalyndaRtWord right_type_text) {
    char left_text[128];
    char right_text[128];

    rt_effective_type_text(left_value, left_type_text, left_text, sizeof(left_text));
    rt_effective_type_text(right_value, right_type_text, right_text, sizeof(right_text));
    return strcmp(left_text, right_text) == 0;
}

bool calynda_rt_is_object(CalyndaRtWord word) { return calynda_rt_as_object(word) != NULL; }

const CalyndaRtObjectHeader *calynda_rt_as_object(CalyndaRtWord word) {
    const CalyndaRtObjectHeader *header;
    if (word == 0 || (word & (sizeof(CalyndaRtWord) - 1)) != 0) {
        return NULL;
    }
    header = (const CalyndaRtObjectHeader *)(uintptr_t)word;
    if (header->magic != CALYNDA_RT_OBJECT_MAGIC) {
        return NULL;
    }
    return header;
}

CalyndaRtWord calynda_rt_make_string_copy(const char *bytes) {
    CalyndaRtString *string_object;
    if (!bytes) {
        bytes = "";
    }
    string_object = rt_new_string_object(bytes, strlen(bytes));
    if (!string_object) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM,
                  "runtime: out of memory while creating string\n");
    }
    return rt_make_object_word(string_object);
}

void calynda_rt_register_static_object(const CalyndaRtObjectHeader *object) {
    if (!object || object->magic != CALYNDA_RT_OBJECT_MAGIC) {
        return;
    }

    rt_register_static_managed((void *)(uintptr_t)object);
}
