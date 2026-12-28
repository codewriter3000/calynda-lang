#include "runtime_internal.h"

static CalyndaRtWord rt_stdout_print(bool has_value, CalyndaRtWord value) {
    if (has_value && !rt_write_word(stdout, value)) {
        fputs("<unformattable>", stdout);
    }
    putchar('\n');
    return 0;
}

static const CalyndaRtArray *rt_require_builtin_array(const char *builtin_name,
                                                      CalyndaRtWord target) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);

    if (!header || header->kind != CALYNDA_RT_OBJECT_ARRAY) {
        char desc[64];
        rt_describe_word(target, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: %s() expects an array argument, got %s\n",
                  builtin_name ? builtin_name : "array builtin",
                  desc);
    }

    return (const CalyndaRtArray *)(const void *)header;
}

static const CalyndaRtString *rt_require_builtin_string(const char *builtin_name,
                                                        CalyndaRtWord target) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);

    if (!header || header->kind != CALYNDA_RT_OBJECT_STRING) {
        char desc[64];
        rt_describe_word(target, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: %s() expects a string argument, got %s\n",
                  builtin_name ? builtin_name : "string builtin",
                  desc);
    }

    return (const CalyndaRtString *)(const void *)header;
}

CalyndaRtWord __calynda_rt_closure_new(CalyndaRtClosureEntry code_ptr,
                                       size_t capture_count,
                                       const CalyndaRtWord *captures) {
    CalyndaRtClosure *closure = rt_new_closure_object(code_ptr, capture_count, captures);

    if (!closure) {
        fprintf(stderr, "runtime: out of memory while creating closure\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }

    return rt_make_object_word(closure);
}

CalyndaRtWord __calynda_rt_call_callable(CalyndaRtWord callable,
                                         size_t argument_count,
                                         const CalyndaRtWord *arguments) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(callable);

    if (!header) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: attempted to call int64 %" PRId64 ", which is not callable\n"
                  "   note: only closures and extern-callables are callable\n",
                  (int64_t)callable);
    }

    switch ((CalyndaRtObjectKind)header->kind) {
    case CALYNDA_RT_OBJECT_CLOSURE: {
        const CalyndaRtClosure *closure = (const CalyndaRtClosure *)(const void *)header;

        return closure->entry(closure->captures,
                              closure->capture_count,
                              arguments,
                              argument_count);
    }
    case CALYNDA_RT_OBJECT_EXTERN_CALLABLE:
        return rt_dispatch_extern_callable((const CalyndaRtExternCallable *)(const void *)header,
                                           argument_count,
                                           arguments);
    default: {
        char desc[64];
        rt_describe_word(callable, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: %s is not callable\n"
                  "   note: only closures and extern-callables are callable\n",
                  desc);
    }
    }
}

CalyndaRtWord calynda_rt_callable_dispatch(CalyndaRtWord callable,
                                           const CalyndaRtWord *arguments,
                                           size_t argument_count) {
    return __calynda_rt_call_callable(callable, argument_count, arguments);
}

CalyndaRtWord __calynda_rt_stdlib_print0(void) {
    return rt_stdout_print(false, 0);
}

/* ---- Heap cells for capture-by-reference -------------------------------- */

CalyndaRtWord __calynda_rt_cell_alloc(CalyndaRtWord initial_value) {
    CalyndaRtWord *cell = malloc(sizeof(CalyndaRtWord));
    if (!cell) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM,
                  "runtime: out of memory while creating capture cell\n");
    }
    *cell = initial_value;
    return (CalyndaRtWord)(uintptr_t)cell;
}

CalyndaRtWord __calynda_rt_cell_read(CalyndaRtWord cell) {
    return *(CalyndaRtWord *)(uintptr_t)cell;
}

CalyndaRtWord __calynda_rt_cell_write(CalyndaRtWord cell, CalyndaRtWord value) {
    *(CalyndaRtWord *)(uintptr_t)cell = value;
    return value;
}

/* ------------------------------------------------------------------------- */

CalyndaRtWord __calynda_rt_stdlib_print1(CalyndaRtWord value) {
    return rt_stdout_print(true, value);
}

static CalyndaRtWord rt_stdin_input(bool has_prompt, CalyndaRtWord prompt) {
    if (has_prompt) {
        rt_write_word(stdout, prompt);
        fflush(stdout);
    }
    return rt_read_input_line();
}

CalyndaRtWord __calynda_rt_stdlib_input0(void) {
    return rt_stdin_input(false, 0);
}

CalyndaRtWord __calynda_rt_stdlib_input1(CalyndaRtWord prompt) {
    return rt_stdin_input(true, prompt);
}

CalyndaRtWord __calynda_rt_member_load(CalyndaRtWord target, const char *member) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);

    if (!header) {
        char desc[64];
        rt_describe_word(target, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: cannot access member '.%s' on %s\n",
                  member ? member : "?", desc);
    }
    if (!member) {
        fprintf(stderr, "runtime: attempted member access with a null member symbol\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    if (header == &__calynda_pkg_stdlib.header && strcmp(member, "print") == 0) {
        return rt_make_object_word(&STDOUT_PRINT_CALLABLE);
    }
    if (header == &__calynda_pkg_stdlib.header && strcmp(member, "input") == 0) {
        return rt_make_object_word(&STDIN_INPUT_CALLABLE);
    }
    if (strcmp(member, "length") == 0) {
        if (header->kind == CALYNDA_RT_OBJECT_STRING) {
            return rt_word_from_signed(
                (long long)((const CalyndaRtString *)(const void *)header)->length);
        }
        if (header->kind == CALYNDA_RT_OBJECT_ARRAY) {
            return rt_word_from_signed(
                (long long)((const CalyndaRtArray *)(const void *)header)->count);
        }
        if (header->kind == CALYNDA_RT_OBJECT_HETERO_ARRAY) {
            return rt_word_from_signed(
                (long long)((const CalyndaRtHeteroArray *)(const void *)header)->count);
        }
    }

    {
        char desc[64];
        rt_describe_word(target, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: %s has no member '%s'\n",
                  desc, member);
    }
}

CalyndaRtWord __calynda_rt_index_load(CalyndaRtWord target, CalyndaRtWord index) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);
    const CalyndaRtWord *elements;
    size_t count;
    size_t offset;

    if (!header ||
        (header->kind != CALYNDA_RT_OBJECT_ARRAY &&
         header->kind != CALYNDA_RT_OBJECT_HETERO_ARRAY &&
         header->kind != CALYNDA_RT_OBJECT_STRING)) {
        char desc[64];
        rt_describe_word(target, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: cannot index %s — only arrays and strings are indexable\n",
                  desc);
    }

    offset = (size_t)rt_signed_from_word(index);

    if (header->kind == CALYNDA_RT_OBJECT_STRING) {
        const CalyndaRtString *string = (const CalyndaRtString *)(const void *)header;

        if (offset >= string->length) {
            rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                      "runtime: string index %zu out of bounds (string length: %zu)\n",
                      offset, string->length);
        }
        return rt_word_from_signed((long long)(unsigned char)string->bytes[offset]);
    }

    if (header->kind == CALYNDA_RT_OBJECT_ARRAY) {
        const CalyndaRtArray *array = (const CalyndaRtArray *)(const void *)header;

        count = array->count;
        elements = array->elements;
    } else {
        const CalyndaRtHeteroArray *array = (const CalyndaRtHeteroArray *)(const void *)header;

        count = array->count;
        elements = array->elements;
        if (offset < count && array->type_desc && array->type_desc->variant_payload_tags &&
            offset < array->type_desc->variant_count &&
            rt_type_tag_is_scalar(array->type_desc->variant_payload_tags[offset])) {
            /* An arr<?> element has no static type, so a scalar is boxed. */
            return rt_box_scalar(elements[offset],
                                 array->type_desc->variant_payload_tags[offset]);
        }
    }

    if (offset >= count) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: array index %zu out of bounds (array length: %zu)\n",
                  offset, count);
    }

    return elements[offset];
}

CalyndaRtWord __calynda_rt_array_literal(size_t element_count,
                                         const CalyndaRtWord *elements,
                                         CalyndaRtWord element_type_tag) {
    CalyndaRtArray *array = rt_new_array_object(element_count, elements,
                                                (CalyndaRtTypeTag)element_type_tag);

    if (!array) {
        fprintf(stderr, "runtime: out of memory while creating array\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }

    return rt_make_object_word(array);
}

CalyndaRtWord __calynda_rt_array_car(CalyndaRtWord target) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);

    if (header && header->kind == CALYNDA_RT_OBJECT_HETERO_ARRAY) {
        const CalyndaRtHeteroArray *arr = (const CalyndaRtHeteroArray *)(const void *)header;

        if (arr->count == 0) {
            fprintf(stderr, "runtime: car() called on an empty hetero array\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
        }
        return __calynda_rt_index_load(target, 0);
    }
    {
        const CalyndaRtArray *array = rt_require_builtin_array("car", target);

        if (array->count == 0) {
            fprintf(stderr, "runtime: car() called on an empty array\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
        }

        return array->elements[0];
    }
}

CalyndaRtWord __calynda_rt_array_cdr(CalyndaRtWord target) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);

    if (header && header->kind == CALYNDA_RT_OBJECT_HETERO_ARRAY) {
        const CalyndaRtHeteroArray *arr = (const CalyndaRtHeteroArray *)(const void *)header;

        if (arr->count == 0) {
            fprintf(stderr, "runtime: cdr() called on an empty hetero array\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
        }
        /* Return a new hetero array without the first element */
        return __calynda_rt_hetero_array_cdr(target);
    }
    {
        const CalyndaRtArray *array = rt_require_builtin_array("cdr", target);
        CalyndaRtArray *tail;

        if (array->count == 0) {
            fprintf(stderr, "runtime: cdr() called on an empty array\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
        }

        tail = rt_new_array_object(array->count - 1,
                                   array->count > 1 ? array->elements + 1 : NULL,
                                   (CalyndaRtTypeTag)array->element_tag);
        if (!tail) {
            fprintf(stderr, "runtime: out of memory while creating array tail\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
        }

        return rt_make_object_word(tail);
    }
}

CalyndaRtWord __calynda_rt_string_cdr(CalyndaRtWord target) {
    const CalyndaRtString *string = rt_require_builtin_string("cdr", target);
    CalyndaRtString *tail;

    if (string->length == 0) {
        fprintf(stderr, "runtime: cdr() called on an empty string\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    tail = rt_new_string_object(string->bytes + 1, string->length - 1);
    if (!tail) {
        fprintf(stderr, "runtime: out of memory while creating string tail\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }

    return rt_make_object_word(tail);
}

void __calynda_rt_store_index(CalyndaRtWord target,
                              CalyndaRtWord index,
                              CalyndaRtWord value) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);
    size_t offset;

    if (!header || header->kind != CALYNDA_RT_OBJECT_ARRAY) {
        char desc[64];
        rt_describe_word(target, desc, sizeof(desc));
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: cannot store by index into %s — only arrays support index assignment\n",
                  desc);
    }

    offset = (size_t)rt_signed_from_word(index);
    if (offset >= ((const CalyndaRtArray *)(const void *)header)->count) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: array index %zu out of bounds (array length: %zu)\n",
                  offset, ((const CalyndaRtArray *)(const void *)header)->count);
    }

    ((CalyndaRtArray *)(void *)header)->elements[offset] = value;
}

void __calynda_rt_store_member(CalyndaRtWord target,
                               const char *member,
                               CalyndaRtWord value) {
    (void)target;
    (void)value;
    /* The compiler rejects member assignment, so only hand-written
     * assembly or a foreign caller reaches this. */
    fprintf(stderr, "runtime: cannot assign to member '%s': members are read-only\n",
            member ? member : "?");
    rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
}

void __calynda_rt_throw(CalyndaRtWord value) {
    RtText text = {0};

    if (!rt_text_append_word(&text, value)) {
        rt_text_free(&text);
        rt_text_append_cstr(&text, "<unformattable>");
    }
    fflush(stdout);
    fprintf(stderr, "Unhandled throw: %s\n", text.data ? text.data : "");
    rt_text_free(&text);
    rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
}

/* Narrows a word to the width and signedness of an integer type tag. */
static CalyndaRtWord rt_truncate_to_integer_tag(CalyndaRtWord word, CalyndaRtTypeTag tag) {
    switch (tag) {
    case CALYNDA_RT_TYPE_INT8:   return rt_word_from_signed((int8_t)word);
    case CALYNDA_RT_TYPE_INT16:  return rt_word_from_signed((int16_t)word);
    case CALYNDA_RT_TYPE_INT32:  return rt_word_from_signed((int32_t)word);
    case CALYNDA_RT_TYPE_UINT8:  return (CalyndaRtWord)(uint8_t)word;
    case CALYNDA_RT_TYPE_UINT16: return (CalyndaRtWord)(uint16_t)word;
    case CALYNDA_RT_TYPE_UINT32: return (CalyndaRtWord)(uint32_t)word;
    default:                     return word;
    }
}

static bool rt_type_tag_is_float(CalyndaRtTypeTag tag) {
    return tag == CALYNDA_RT_TYPE_FLOAT32 || tag == CALYNDA_RT_TYPE_FLOAT64;
}

static bool rt_type_tag_is_unsigned_integer(CalyndaRtTypeTag tag) {
    return tag == CALYNDA_RT_TYPE_UINT8 || tag == CALYNDA_RT_TYPE_UINT16 ||
           tag == CALYNDA_RT_TYPE_UINT32 || tag == CALYNDA_RT_TYPE_UINT64;
}

/* Truncates a float towards zero into a 64-bit integer. Values outside the
 * integer's range take the nearest end of it, and NaN becomes 0. */
static CalyndaRtWord rt_float_to_integer_word(double value, bool to_unsigned) {
    if (value != value) {
        return 0;
    }
    if (to_unsigned) {
        if (value <= 0.0) {
            return 0;
        }
        return value >= 18446744073709551616.0 ? UINT64_MAX : (CalyndaRtWord)(uint64_t)value;
    }
    if (value >= 9223372036854775808.0) {
        return rt_word_from_signed(INT64_MAX);
    }
    if (value <= -9223372036854775808.0) {
        return rt_word_from_signed(INT64_MIN);
    }
    return rt_word_from_signed((long long)value);
}

/*
 * Converts `source` to `target_type_tag`. `source_type_tag` is the static
 * type the compiler saw: a scalar source is used as a number and is never
 * dereferenced to find out whether it might be an object.
 */
CalyndaRtWord __calynda_rt_cast_value(CalyndaRtWord source,
                                      CalyndaRtTypeTag target_type_tag,
                                      CalyndaRtTypeTag source_type_tag) {
    bool source_is_scalar;

    /* A dynamic source may be a boxed scalar: continue with what it holds. */
    if (!rt_type_tag_is_scalar(source_type_tag)) {
        (void)rt_unbox(source, &source, &source_type_tag);
    }
    source_is_scalar = rt_type_tag_is_scalar(source_type_tag);

    switch (target_type_tag) {
    case CALYNDA_RT_TYPE_BOOL:
        if (rt_type_tag_is_float(source_type_tag)) {
            return rt_double_from_word(source) != 0.0 ? 1 : 0;
        }
        return source != 0 ? 1 : 0;

    case CALYNDA_RT_TYPE_INT8:
    case CALYNDA_RT_TYPE_INT16:
    case CALYNDA_RT_TYPE_INT32:
    case CALYNDA_RT_TYPE_INT64:
    case CALYNDA_RT_TYPE_UINT8:
    case CALYNDA_RT_TYPE_UINT16:
    case CALYNDA_RT_TYPE_UINT32:
    case CALYNDA_RT_TYPE_UINT64:
    case CALYNDA_RT_TYPE_CHAR: {
        const CalyndaRtObjectHeader *header =
            source_is_scalar ? NULL : calynda_rt_as_object(source);

        if (header && header->kind == CALYNDA_RT_OBJECT_STRING) {
            const char *bytes = ((const CalyndaRtString *)(const void *)header)->bytes;

            return rt_truncate_to_integer_tag(rt_word_from_signed(strtoll(bytes, NULL, 10)),
                                              target_type_tag);
        }
        if (rt_type_tag_is_float(source_type_tag)) {
            source = rt_float_to_integer_word(rt_double_from_word(source),
                                              target_type_tag == CALYNDA_RT_TYPE_UINT64);
        }
        return rt_truncate_to_integer_tag(source, target_type_tag);
    }

    case CALYNDA_RT_TYPE_STRING: {
        RtText text = {0};
        CalyndaRtString *string;

        if (!source_is_scalar && rt_is_runtime_string_word(source)) {
            return source;
        }
        if (!rt_text_append_typed(&text, source, source_type_tag)) {
            fprintf(stderr, "runtime: failed to stringify cast source\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
        }
        string = rt_new_string_object(text.data ? text.data : "", text.length);
        rt_text_free(&text);
        if (!string) {
            rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM, "runtime: out of memory while creating a string\n");
        }
        return rt_make_object_word(string);
    }

    case CALYNDA_RT_TYPE_EXTERNAL:
        /* Into a dynamic slot: a scalar takes its type with it. */
        return source_is_scalar ? rt_box_scalar(source, source_type_tag) : source;

    case CALYNDA_RT_TYPE_FLOAT32:
    case CALYNDA_RT_TYPE_FLOAT64: {
        const CalyndaRtObjectHeader *header =
            source_is_scalar ? NULL : calynda_rt_as_object(source);
        double value;

        if (header && header->kind == CALYNDA_RT_OBJECT_STRING) {
            value = strtod(((const CalyndaRtString *)(const void *)header)->bytes, NULL);
        } else if (rt_type_tag_is_float(source_type_tag)) {
            value = rt_double_from_word(source);
        } else if (!source_is_scalar) {
            return source;
        } else if (rt_type_tag_is_unsigned_integer(source_type_tag)) {
            value = (double)(uint64_t)source;
        } else {
            value = (double)rt_signed_from_word(source);
        }
        if (target_type_tag == CALYNDA_RT_TYPE_FLOAT32) {
            value = (double)(float)value;
        }
        return rt_word_from_double(value);
    }

    case CALYNDA_RT_TYPE_ARRAY:
    case CALYNDA_RT_TYPE_CLOSURE:
    case CALYNDA_RT_TYPE_RAW_WORD:
    case CALYNDA_RT_TYPE_VOID:
    case CALYNDA_RT_TYPE_UNION:
    case CALYNDA_RT_TYPE_HETERO_ARRAY:
        return source;
    }

    return source;
}

int calynda_rt_start_process(CalyndaRtProgramStartEntry entry, int argc, char **argv) {
    CalyndaRtWord *volatile elements = NULL;
    CalyndaRtWord arguments = 0;
    /* Read again after a longjmp back into this function. */
    volatile size_t argument_count = 0;
    size_t i;
    CalyndaRtWord result = 0;
    RtFailureContext failure;
    int exit_code = 0;
    int process_failure;

    if (!entry) {
        fprintf(stderr, "runtime: missing native start entry\n");
        return CALYNDA_RT_EXIT_RUNTIME_ERROR;
    }

    rt_gc_init();
    rt_reset_process_failure();
    rt_failure_context_push(&failure);
    if (setjmp(failure.jump) == 0) {
        if (argc > 1) {
            argument_count = (size_t)(argc - 1);
            elements = calloc(argument_count, sizeof(*elements));
            if (!elements) {
                fprintf(stderr, "runtime: out of memory while boxing process arguments\n");
                exit_code = CALYNDA_RT_EXIT_RUNTIME_OOM;
                goto cleanup;
            }
            for (i = 0; i < argument_count; i++) {
                ((CalyndaRtWord *)elements)[i] = calynda_rt_make_string_copy(argv[i + 1]);
            }
        }

        arguments = __calynda_rt_array_literal(argument_count, (const CalyndaRtWord *)elements,
                                               CALYNDA_RT_TYPE_RAW_WORD);
        free((void *)elements);
        elements = NULL;

        result = entry(arguments);
        exit_code = (int)(int32_t)result;
    } else {
        exit_code = failure.exit_code != 0
            ? failure.exit_code
            : CALYNDA_RT_EXIT_RUNTIME_ERROR;
    }

cleanup:
    free((void *)elements);
    rt_gc_shutdown();
    rt_failure_context_pop(&failure);

    process_failure = rt_process_failure_code();
    rt_reset_process_failure();
    if (exit_code == 0 && process_failure != 0) {
        return process_failure;
    }
    return exit_code;
}

void __calynda_rt_division_by_zero(void) {
    rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR, "runtime: division by zero\n");
}

CalyndaRtWord __calynda_rt_string_equals(CalyndaRtWord left, CalyndaRtWord right) {
    const CalyndaRtString *left_string;
    const CalyndaRtString *right_string;

    if (left == right) {
        return 1;
    }
    if (left == 0 || right == 0) {
        return 0;
    }
    left_string = (const CalyndaRtString *)(const void *)calynda_rt_as_object(left);
    right_string = (const CalyndaRtString *)(const void *)calynda_rt_as_object(right);
    if (!left_string || !right_string ||
        left_string->header.kind != CALYNDA_RT_OBJECT_STRING ||
        right_string->header.kind != CALYNDA_RT_OBJECT_STRING) {
        return 0;
    }
    return left_string->length == right_string->length &&
           memcmp(left_string->bytes, right_string->bytes, left_string->length) == 0;
}

/*
 * A call through a value of static type `external`. The caller cannot know
 * the callee's signature, so it passes every argument as a dynamic value;
 * the signature stored in front of the closure entry says which parameters
 * want a plain scalar and whether the result has to be boxed on the way out.
 */
CalyndaRtWord __calynda_rt_call_dynamic(CalyndaRtWord callable,
                                        size_t argument_count,
                                        const CalyndaRtWord *arguments) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(callable);
    const CalyndaRtClosure *closure;
    const uint64_t *signature;
    CalyndaRtWord inline_arguments[8];
    CalyndaRtWord *converted = inline_arguments;
    CalyndaRtTypeTag return_tag;
    CalyndaRtWord result;
    size_t parameter_count;
    size_t i;

    if (!header || header->kind != CALYNDA_RT_OBJECT_CLOSURE) {
        return __calynda_rt_call_callable(callable, argument_count, arguments);
    }
    closure = (const CalyndaRtClosure *)(const void *)header;
    signature = (const uint64_t *)(uintptr_t)closure->entry;
    if ((signature[-1] >> 32) != CALYNDA_RT_SIGNATURE_MAGIC) {
        /* Not compiled with a signature: call it as it is. */
        return __calynda_rt_call_callable(callable, argument_count, arguments);
    }
    parameter_count = (size_t)((signature[-1] >> 8) & 0xFFFFu);
    return_tag = (CalyndaRtTypeTag)(signature[-1] & 0xFFu);
    if (argument_count != parameter_count) {
        rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_ERROR,
                  "runtime: a function taking %zu argument(s) was called with %zu\n",
                  parameter_count, argument_count);
    }
    if (argument_count > sizeof(inline_arguments) / sizeof(inline_arguments[0])) {
        converted = malloc(argument_count * sizeof(*converted));
        if (!converted) {
            rt_fatalf(CALYNDA_RT_EXIT_RUNTIME_OOM, "runtime: out of memory while calling a function\n");
        }
    }
    for (i = 0; i < argument_count; i++) {
        CalyndaRtTypeTag parameter_tag = (CalyndaRtTypeTag)signature[-2 - (ptrdiff_t)i];

        converted[i] = rt_type_tag_is_scalar(parameter_tag)
            ? __calynda_rt_cast_value(arguments[i], parameter_tag, CALYNDA_RT_TYPE_EXTERNAL)
            : arguments[i];
    }
    result = closure->entry(closure->captures, closure->capture_count, converted, argument_count);
    if (converted != inline_arguments) {
        free(converted);
    }
    if (return_tag == CALYNDA_RT_TYPE_VOID) {
        return 0;
    }
    return rt_type_tag_is_scalar(return_tag) ? rt_box_scalar(result, return_tag) : result;
}
