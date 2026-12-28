#ifndef CALYNDA_RUNTIME_H
#define CALYNDA_RUNTIME_H

#include <stdbool.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>

typedef uint64_t CalyndaRtWord;

#define CALYNDA_RT_EXIT_RUNTIME_ERROR 70
#define CALYNDA_RT_EXIT_RUNTIME_OOM   71

typedef CalyndaRtWord (*CalyndaRtProgramStartEntry)(CalyndaRtWord arguments);

#define CALYNDA_RT_OBJECT_MAGIC 0x434C5944u

typedef enum {
    CALYNDA_RT_OBJECT_STRING = 0,
    CALYNDA_RT_OBJECT_ARRAY,
    CALYNDA_RT_OBJECT_CLOSURE,
    CALYNDA_RT_OBJECT_PACKAGE,
    CALYNDA_RT_OBJECT_EXTERN_CALLABLE,
    CALYNDA_RT_OBJECT_UNION,
    CALYNDA_RT_OBJECT_HETERO_ARRAY,
    CALYNDA_RT_OBJECT_THREAD,
    CALYNDA_RT_OBJECT_MUTEX,
    CALYNDA_RT_OBJECT_FUTURE,
    CALYNDA_RT_OBJECT_ATOMIC,
    CALYNDA_RT_OBJECT_BOX
} CalyndaRtObjectKind;

typedef enum {
    CALYNDA_RT_TEMPLATE_TAG_TEXT = 0,
    /* A value whose static type the compiler could not name. */
    CALYNDA_RT_TEMPLATE_TAG_VALUE,
    /*
     * A value of known static type: the tag is this base plus the
     * CalyndaRtTypeTag of the value, so the runtime formats it from its type
     * and never has to inspect the bits to guess what it is.
     */
    CALYNDA_RT_TEMPLATE_TAG_TYPED_BASE = 0x100
} CalyndaRtTemplateTag;

typedef enum {
    CALYNDA_RT_EXTERN_CALL_STDOUT_PRINT = 0,
    CALYNDA_RT_EXTERN_CALL_STDIN_INPUT  = 1
} CalyndaRtExternCallableKind;

/* CalyndaRtTypeTag and its name table are generated from surface/types.def. */
#include "../surface/type_tags.h"

typedef struct {
    uint32_t  magic;
    uint32_t  kind;
    uintptr_t gc_word; /* reserved for GC backend (e.g. mark bit) */
} CalyndaRtObjectHeader;

typedef struct {
    CalyndaRtObjectHeader header;
    size_t                length;
    char                 *bytes;
} CalyndaRtString;

typedef struct {
    CalyndaRtObjectHeader header;
    size_t                count;
    CalyndaRtWord        *elements;
    /* CalyndaRtTypeTag of every element, so an array can format its own
     * contents. Appended: count and elements keep their offsets. */
    uint64_t              element_tag;
} CalyndaRtArray;

typedef CalyndaRtWord (*CalyndaRtClosureEntry)(const CalyndaRtWord *captures,
                                               size_t capture_count,
                                               const CalyndaRtWord *arguments,
                                               size_t argument_count);

typedef struct {
    CalyndaRtObjectHeader header;
    CalyndaRtClosureEntry entry;
    size_t                capture_count;
    CalyndaRtWord        *captures;
} CalyndaRtClosure;

typedef struct {
    CalyndaRtObjectHeader header;
    const char           *name;
} CalyndaRtPackage;

typedef struct {
    CalyndaRtObjectHeader     header;
    CalyndaRtExternCallableKind kind;
    const char               *name;
} CalyndaRtExternCallable;

typedef struct {
    CalyndaRtWord tag;
    CalyndaRtWord payload;
} CalyndaRtTemplatePart;

typedef struct {
    const char       *name;
    size_t            generic_param_count;
    const CalyndaRtTypeTag *generic_param_tags;
    size_t            variant_count;
    const char *const *variant_names;
    const CalyndaRtTypeTag *variant_payload_tags;
} CalyndaRtTypeDescriptor;

typedef struct {
    CalyndaRtObjectHeader        header;
    const CalyndaRtTypeDescriptor *type_desc;
    uint32_t                      tag;
    CalyndaRtWord                 payload;
} CalyndaRtUnion;

typedef struct {
    CalyndaRtObjectHeader  header;
    const CalyndaRtTypeDescriptor *type_desc;
    size_t                 count;
    CalyndaRtWord         *elements;
} CalyndaRtHeteroArray;

typedef struct {
    CalyndaRtObjectHeader header;
    pthread_t             thread;
    bool                  joined;
} CalyndaRtThread;

typedef struct {
    CalyndaRtObjectHeader header;
    pthread_mutex_t       mutex;
} CalyndaRtMutex;

/*
 * Future<T>: spawned from a non-void callable.
 * The thread trampoline writes `result` before exiting; pthread_join()
 * in future_get provides the required happens-before guarantee so no
 * additional mutex is needed for the result field itself.
 */
typedef struct {
    CalyndaRtObjectHeader header;
    pthread_t             thread;
    bool                  joined;
    CalyndaRtWord         result;
    CalyndaRtWord         callable; /* strong ref keeps callable alive */
} CalyndaRtFuture;

/*
 * Atomic<T>: single-word value backed by C11 _Atomic.
 * Supports load, store, and exchange with sequentially-consistent ordering.
 */
typedef struct {
    CalyndaRtObjectHeader   header;
    _Atomic CalyndaRtWord   value;
} CalyndaRtAtomic;

/*
 * A scalar held where the static type is `external` (a `var` parameter, an
 * element read from arr<?>, the result of a call through an untyped value).
 *
 * The value model: a word whose static type is a scalar is that number. A
 * word whose static type is `external` is null, a pointer to an object, or a
 * pointer to one of these boxes, which records the scalar's type. Dynamic
 * values therefore always know their type, and the runtime never has to
 * guess whether a number might be a pointer.
 */
typedef struct {
    CalyndaRtObjectHeader header;
    uint64_t              type_tag; /* CalyndaRtTypeTag of the payload */
    CalyndaRtWord         payload;
} CalyndaRtBox;

/*
 * Every closure entry point is preceded in the code section by its
 * signature, so a call through an untyped value can convert arguments and
 * the result:
 *
 *     entry[-1]      head: magic (high 32 bits), parameter count (bits 8-23),
 *                    return type tag (bits 0-7)
 *     entry[-2 - i]  type tag of parameter i
 */
#define CALYNDA_RT_SIGNATURE_MAGIC 0x43535347u

#define CALYNDA_RT_THREAD_SPAWN   "__calynda_rt_thread_spawn"
#define CALYNDA_RT_THREAD_JOIN    "__calynda_rt_thread_join"
#define CALYNDA_RT_THREAD_CANCEL  "__calynda_rt_thread_cancel"
#define CALYNDA_RT_MUTEX_NEW      "__calynda_rt_mutex_new"
#define CALYNDA_RT_MUTEX_LOCK     "__calynda_rt_mutex_lock"
#define CALYNDA_RT_MUTEX_UNLOCK   "__calynda_rt_mutex_unlock"
/* Future helpers */
#define CALYNDA_RT_FUTURE_SPAWN   "__calynda_rt_future_spawn"
#define CALYNDA_RT_FUTURE_GET     "__calynda_rt_future_get"
#define CALYNDA_RT_FUTURE_CANCEL  "__calynda_rt_future_cancel"
/* Atomic helpers */
#define CALYNDA_RT_ATOMIC_NEW      "__calynda_rt_atomic_new"
#define CALYNDA_RT_ATOMIC_LOAD     "__calynda_rt_atomic_load"
#define CALYNDA_RT_ATOMIC_STORE    "__calynda_rt_atomic_store"
#define CALYNDA_RT_ATOMIC_EXCHANGE "__calynda_rt_atomic_exchange"
#define CALYNDA_RT_FENCE           "__calynda_rt_fence"
#define CALYNDA_RT_CACHE_CLEAN     "__calynda_rt_cache_clean"
#define CALYNDA_RT_CACHE_FINAL     "__calynda_rt_cache_final"
#define CALYNDA_RT_ARRAY_CAR       "__calynda_rt_array_car"
#define CALYNDA_RT_ARRAY_CDR       "__calynda_rt_array_cdr"
#define CALYNDA_RT_STRING_CDR      "__calynda_rt_string_cdr"
#define CALYNDA_TYPEOF             "__calynda_typeof"
#define CALYNDA_ISINT              "__calynda_isint"
#define CALYNDA_ISFLOAT            "__calynda_isfloat"
#define CALYNDA_ISBOOL             "__calynda_isbool"
#define CALYNDA_ISSTRING           "__calynda_isstring"
#define CALYNDA_ISARRAY            "__calynda_isarray"
#define CALYNDA_ISSAMETYPE         "__calynda_issametype"

extern CalyndaRtPackage __calynda_pkg_stdlib;

bool calynda_rt_is_object(CalyndaRtWord word);
const CalyndaRtObjectHeader *calynda_rt_as_object(CalyndaRtWord word);
const char *calynda_rt_object_kind_name(CalyndaRtObjectKind kind);
const char *calynda_rt_type_tag_name(CalyndaRtTypeTag tag);

bool calynda_rt_dump_layout(FILE *out);
char *calynda_rt_dump_layout_to_string(void);

bool calynda_rt_format_word(CalyndaRtWord word, char *buffer, size_t buffer_size);
const char *calynda_rt_string_bytes(CalyndaRtWord word);
size_t calynda_rt_array_length(CalyndaRtWord word);
int calynda_rt_start_process(CalyndaRtProgramStartEntry entry, int argc, char **argv);
void calynda_rt_register_static_object(const CalyndaRtObjectHeader *object);

CalyndaRtWord calynda_rt_make_string_copy(const char *bytes);

CalyndaRtWord __calynda_rt_closure_new(CalyndaRtClosureEntry code_ptr,
                                       size_t capture_count,
                                       const CalyndaRtWord *captures);
CalyndaRtWord calynda_rt_callable_dispatch(CalyndaRtWord callable,
                                           const CalyndaRtWord *arguments,
                                           size_t argument_count);
CalyndaRtWord __calynda_rt_call_callable(CalyndaRtWord callable,
                                         size_t argument_count,
                                         const CalyndaRtWord *arguments);
/* A call through a value of static type `external`: arguments and the
 * result are dynamic values (see CalyndaRtBox). */
CalyndaRtWord __calynda_rt_call_dynamic(CalyndaRtWord callable,
                                        size_t argument_count,
                                        const CalyndaRtWord *arguments);
CalyndaRtWord __calynda_rt_member_load(CalyndaRtWord target, const char *member);
CalyndaRtWord __calynda_rt_stdlib_print0(void);
CalyndaRtWord __calynda_rt_stdlib_print1(CalyndaRtWord value);
CalyndaRtWord __calynda_rt_stdlib_input0(void);
CalyndaRtWord __calynda_rt_stdlib_input1(CalyndaRtWord prompt);
CalyndaRtWord __calynda_rt_index_load(CalyndaRtWord target, CalyndaRtWord index);
CalyndaRtWord __calynda_rt_array_literal(size_t element_count,
                                         const CalyndaRtWord *elements,
                                         CalyndaRtWord element_type_tag);
CalyndaRtWord __calynda_rt_array_car(CalyndaRtWord target);
CalyndaRtWord __calynda_rt_array_cdr(CalyndaRtWord target);
CalyndaRtWord __calynda_rt_string_cdr(CalyndaRtWord target);
CalyndaRtWord __calynda_rt_template_build(size_t part_count,
                                          const CalyndaRtTemplatePart *parts);
void __calynda_rt_store_index(CalyndaRtWord target,
                              CalyndaRtWord index,
                              CalyndaRtWord value);
void __calynda_rt_store_member(CalyndaRtWord target,
                               const char *member,
                               CalyndaRtWord value);
void __calynda_rt_throw(CalyndaRtWord value) __attribute__((noreturn));
/* 1 when both strings have the same contents (or both are null), else 0. */
CalyndaRtWord __calynda_rt_string_equals(CalyndaRtWord left, CalyndaRtWord right);
/* Called by generated code when an integer divisor is zero. */
void __calynda_rt_division_by_zero(void) __attribute__((noreturn));
CalyndaRtWord __calynda_rt_cast_value(CalyndaRtWord source,
                                      CalyndaRtTypeTag target_type_tag,
                                      CalyndaRtTypeTag source_type_tag);

CalyndaRtWord __calynda_rt_union_new(const CalyndaRtTypeDescriptor *type_desc,
                                     uint32_t variant_tag,
                                     CalyndaRtWord payload);
uint32_t __calynda_rt_union_get_tag(CalyndaRtWord value);
CalyndaRtWord __calynda_rt_union_get_payload(CalyndaRtWord value);
bool __calynda_rt_union_check_tag(CalyndaRtWord value, uint32_t expected_tag);

CalyndaRtWord __calynda_rt_hetero_array_new(const CalyndaRtTypeDescriptor *type_desc,
                                            size_t element_count,
                                            const CalyndaRtWord *elements);
CalyndaRtTypeTag __calynda_rt_hetero_array_get_tag(CalyndaRtWord target, CalyndaRtWord index);
CalyndaRtWord __calynda_rt_hetero_array_append(CalyndaRtWord arr, CalyndaRtWord element);
CalyndaRtWord __calynda_rt_hetero_array_prepend(CalyndaRtWord element, CalyndaRtWord arr);
CalyndaRtWord __calynda_rt_hetero_array_cdr(CalyndaRtWord arr);

CalyndaRtWord __calynda_rt_thread_spawn(CalyndaRtWord callable);
void          __calynda_rt_thread_join(CalyndaRtWord thread_handle);
void          __calynda_rt_thread_cancel(CalyndaRtWord thread_handle);
CalyndaRtWord __calynda_rt_mutex_new(void);
void          __calynda_rt_mutex_lock(CalyndaRtWord mutex_handle);
void          __calynda_rt_mutex_unlock(CalyndaRtWord mutex_handle);

/* Future helpers: spawn returns Future object, get joins and
   returns the stored result, cancel calls pthread_cancel + join. */
CalyndaRtWord __calynda_rt_future_spawn(CalyndaRtWord callable);
CalyndaRtWord __calynda_rt_future_get(CalyndaRtWord future_handle);
void          __calynda_rt_future_cancel(CalyndaRtWord future_handle);

/* Atomic helpers: single-word SC atomic operations. */
CalyndaRtWord __calynda_rt_atomic_new(CalyndaRtWord initial_value);
CalyndaRtWord __calynda_rt_atomic_load(CalyndaRtWord atomic_handle);
void          __calynda_rt_atomic_store(CalyndaRtWord atomic_handle,
                                        CalyndaRtWord value);
CalyndaRtWord __calynda_rt_atomic_exchange(CalyndaRtWord atomic_handle,
                                           CalyndaRtWord new_value);
void          __calynda_rt_fence(void);
void          __calynda_rt_cache_clean(CalyndaRtWord address);
void          __calynda_rt_cache_final(void);

CalyndaRtWord __calynda_typeof(CalyndaRtWord value, CalyndaRtWord type_text);
CalyndaRtWord __calynda_isint(CalyndaRtWord value, CalyndaRtWord type_text);
CalyndaRtWord __calynda_isfloat(CalyndaRtWord value, CalyndaRtWord type_text);
CalyndaRtWord __calynda_isbool(CalyndaRtWord value, CalyndaRtWord type_text);
CalyndaRtWord __calynda_isstring(CalyndaRtWord value, CalyndaRtWord type_text);
CalyndaRtWord __calynda_isarray(CalyndaRtWord value, CalyndaRtWord type_text);
CalyndaRtWord __calynda_issametype(CalyndaRtWord left_value,
                                   CalyndaRtWord left_type_text,
                                   CalyndaRtWord right_value,
                                   CalyndaRtWord right_type_text);

/* Manual memory pointer operations */
CalyndaRtWord __calynda_deref(CalyndaRtWord ptr);
CalyndaRtWord __calynda_deref_sized(CalyndaRtWord ptr, CalyndaRtWord size);
CalyndaRtWord __calynda_float32_from_bits(CalyndaRtWord bits);
CalyndaRtWord __calynda_float32_to_bits(CalyndaRtWord word);
CalyndaRtWord __calynda_mmio_deref(CalyndaRtWord ptr);
CalyndaRtWord __calynda_mmio_deref_sized(CalyndaRtWord ptr, CalyndaRtWord size);
CalyndaRtWord __calynda_addr(CalyndaRtWord value);
CalyndaRtWord __calynda_offset(CalyndaRtWord ptr, CalyndaRtWord count);
CalyndaRtWord __calynda_offset_stride(CalyndaRtWord ptr, CalyndaRtWord count,
                                      CalyndaRtWord stride);
void          __calynda_store(CalyndaRtWord ptr, CalyndaRtWord value);
void          __calynda_mmio_store(CalyndaRtWord ptr, CalyndaRtWord value);
void          __calynda_store_sized(CalyndaRtWord ptr, CalyndaRtWord value,
                                    CalyndaRtWord size);
void          __calynda_mmio_store_sized(CalyndaRtWord ptr, CalyndaRtWord value,
                                         CalyndaRtWord size);
/* stackalloc() returns scratch storage whose lifetime ends with the enclosing
    manual scope once compiler-inserted cleanup runs. */
CalyndaRtWord __calynda_stackalloc(CalyndaRtWord size);

/* Bounds-checked memory operations (manual checked {} mode). */
CalyndaRtWord __calynda_bc_malloc(CalyndaRtWord size);
CalyndaRtWord __calynda_bc_calloc(CalyndaRtWord n, CalyndaRtWord size);
CalyndaRtWord __calynda_bc_realloc(CalyndaRtWord ptr, CalyndaRtWord new_size);
void          __calynda_bc_free(CalyndaRtWord ptr);
CalyndaRtWord __calynda_bc_stackalloc(CalyndaRtWord size);
CalyndaRtWord __calynda_bc_deref(CalyndaRtWord ptr, CalyndaRtWord size);
void          __calynda_bc_store(CalyndaRtWord ptr, CalyndaRtWord value, CalyndaRtWord size);
CalyndaRtWord __calynda_bc_offset(CalyndaRtWord ptr, CalyndaRtWord idx,
                                  CalyndaRtWord elem_size);

/* Non-local return (NLR) slot — used by |var block parameters */
typedef struct {
    bool           pending;
    CalyndaRtWord  value;
} CalyndaRtNlrSlot;

#define CALYNDA_RT_NLR_MAX_DEPTH 64

/* Push a fresh NLR slot onto the thread-local stack and return a pointer to it. */
CalyndaRtNlrSlot *__calynda_rt_nlr_push(void);
/* Mark the slot as triggered with the given return value. */
void              __calynda_rt_nlr_invoke(CalyndaRtNlrSlot *slot, CalyndaRtWord value);
/* Pop the slot; returns 1 if NLR was triggered, 0 otherwise. */
CalyndaRtWord     __calynda_rt_nlr_check_pop(CalyndaRtNlrSlot *slot);
/* Retrieve the stored return value from the slot. */
CalyndaRtWord     __calynda_rt_nlr_get_value(CalyndaRtNlrSlot *slot);

#endif /* CALYNDA_RUNTIME_H */
