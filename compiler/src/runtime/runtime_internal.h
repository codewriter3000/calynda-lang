#ifndef RUNTIME_INTERNAL_H
#define RUNTIME_INTERNAL_H

#include "runtime.h"
#include "runtime_gc.h"

#include <inttypes.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Global static objects (defined in runtime.c) */
extern CalyndaRtExternCallable STDOUT_PRINT_CALLABLE;
extern CalyndaRtExternCallable STDIN_INPUT_CALLABLE;

/* runtime.c — object lifecycle helpers */
bool rt_reserve_items(void **items, size_t *capacity, size_t needed, size_t item_size);
void rt_free_managed_object(void *pointer);
typedef struct RtFailureContext {
    jmp_buf jump;
    int exit_code;
    struct RtFailureContext *previous;
} RtFailureContext;
void rt_failure_context_push(RtFailureContext *context);
void rt_failure_context_pop(RtFailureContext *context);
void rt_record_process_failure(int exit_code);
int rt_process_failure_code(void);
void rt_reset_process_failure(void);
_Noreturn void rt_fatal_now(int exit_code);
_Noreturn void rt_fatalf(int exit_code, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
void rt_describe_word(CalyndaRtWord word, char *buffer, size_t buffer_size);
CalyndaRtWord rt_make_object_word(void *pointer);
CalyndaRtString *rt_new_string_object(const char *bytes, size_t length);
CalyndaRtArray *rt_new_array_object(size_t element_count,
                                    const CalyndaRtWord *elements,
                                    CalyndaRtTypeTag element_tag);
CalyndaRtClosure *rt_new_closure_object(CalyndaRtClosureEntry code_ptr,
                                        size_t capture_count,
                                        const CalyndaRtWord *captures);

/* runtime_format.c — formatting utilities */
bool rt_format_word_internal(CalyndaRtWord word, char *buffer, size_t buffer_size);
/* Formats a word whose static type the compiler supplied. Scalars are never
 * inspected as pointers. */
bool rt_format_typed_word(CalyndaRtWord word,
                          CalyndaRtTypeTag tag,
                          char *buffer,
                          size_t buffer_size);
/* True for types whose words are plain numbers, never object pointers. */
bool rt_type_tag_is_scalar(CalyndaRtTypeTag tag);
/* Growable text for formatting; start from {0} and release with rt_text_free. */
typedef struct {
    char  *data;
    size_t length;
    size_t capacity;
} RtText;
void rt_text_free(RtText *text);
/*
 * Floats: a float64 word holds the bits of a double. A float32 word also
 * holds a double, one whose value float32 can represent exactly, so every
 * float is read the same way.
 */
static inline double rt_double_from_word(CalyndaRtWord word) {
    double value;

    memcpy(&value, &word, sizeof(value));
    return value;
}

static inline CalyndaRtWord rt_word_from_double(double value) {
    CalyndaRtWord word;

    memcpy(&word, &value, sizeof(word));
    return word;
}

/* Boxed scalars: see CalyndaRtBox. */
CalyndaRtWord rt_box_scalar(CalyndaRtWord payload, CalyndaRtTypeTag tag);
/* If `word` is a box, stores its payload and tag and returns true. */
bool rt_unbox(CalyndaRtWord word, CalyndaRtWord *payload_out, CalyndaRtTypeTag *tag_out);
/* Full type text of a dynamic value, e.g. "int32", "string", "int32[]". */
void rt_dynamic_type_text(CalyndaRtWord value, char *buffer, size_t buffer_size);
bool rt_text_append(RtText *text, const char *bytes, size_t length);
bool rt_text_append_cstr(RtText *text, const char *bytes);
/* Appends a formatted value in full; these never truncate. */
bool rt_text_append_word(RtText *text, CalyndaRtWord word);
bool rt_text_append_typed(RtText *text, CalyndaRtWord word, CalyndaRtTypeTag tag);
bool rt_write_word(FILE *out, CalyndaRtWord word);
CalyndaRtWord rt_read_input_line(void);
CalyndaRtWord rt_word_from_signed(long long value);
long long rt_signed_from_word(CalyndaRtWord value);
bool rt_is_runtime_string_word(CalyndaRtWord word);
CalyndaRtThread *rt_new_thread_object(void);
CalyndaRtMutex *rt_new_mutex_object(void);
CalyndaRtFuture *rt_new_future_object(CalyndaRtWord callable);
CalyndaRtAtomic *rt_new_atomic_object(void);
CalyndaRtWord rt_dispatch_extern_callable(const CalyndaRtExternCallable *callable,
                                          size_t argument_count,
                                          const CalyndaRtWord *arguments);

#endif
