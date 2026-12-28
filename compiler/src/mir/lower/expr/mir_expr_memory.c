#include "mir_internal.h"

/* Replaces `value` with the result of calling a one-argument runtime
 * helper on it. */
static bool mr_convert_through_helper(MirUnitBuildContext *context,
                                      AstSourceSpan source_span,
                                      const char *helper_name,
                                      CheckedType result_type,
                                      MirValue *value) {
    MirInstruction instruction;

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CALL;
    if (!mr_value_from_global(context->build, helper_name, result_type,
                              &instruction.as.call.callee)) {
        return false;
    }
    instruction.as.call.has_result = true;
    instruction.as.call.dest_temp = context->unit->next_temp_index++;
    instruction.as.call.argument_count = 1;
    instruction.as.call.arguments = calloc(1, sizeof(*instruction.as.call.arguments));
    if (!instruction.as.call.arguments || !mr_current_block(context)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while lowering a typed memory access.");
        return false;
    }
    instruction.as.call.arguments[0] = *value;
    if (!mr_append_instruction(mr_current_block(context), instruction)) {
        instruction.as.call.arguments[0] = mr_invalid_value();
        mr_instruction_free(&instruction);
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while lowering a typed memory access.");
        return false;
    }
    memset(value, 0, sizeof(*value));
    value->kind = MIR_VALUE_TEMP;
    value->type = result_type;
    value->as.temp_index = instruction.as.call.dest_temp;
    return true;
}

static CheckedType mr_raw_word_type(void) {
    CheckedType type;

    memset(&type, 0, sizeof(type));
    type.kind = CHECKED_TYPE_VALUE;
    type.primitive = AST_PRIMITIVE_INT64;
    return type;
}

static bool mr_memory_element_is(const HirExpression *expression, AstPrimitiveType primitive) {
    return expression->as.memory_op.has_element_type &&
           expression->as.memory_op.element_type.kind == CHECKED_TYPE_VALUE &&
           expression->as.memory_op.element_type.array_depth == 0 &&
           expression->as.memory_op.element_type.primitive == primitive;
}

/*
 * Memory holds a value in its type's own size, and a register holds it in
 * the compiler's word form. Reading ptr<int8> has to sign-extend the byte,
 * and a float32 is four bytes in memory but a double in a register.
 */
static bool mr_normalize_loaded_value(MirUnitBuildContext *context,
                                      const HirExpression *expression,
                                      MirValue *value) {
    CheckedType element_type = expression->as.memory_op.element_type;
    MirInstruction instruction;

    if (!expression->as.memory_op.has_element_type ||
        element_type.kind != CHECKED_TYPE_VALUE || element_type.array_depth != 0) {
        return true;
    }
    if (element_type.primitive == AST_PRIMITIVE_FLOAT32) {
        return mr_convert_through_helper(context, expression->source_span,
                                         "__calynda_float32_from_bits", element_type, value);
    }
    if (element_type.primitive != AST_PRIMITIVE_INT8 &&
        element_type.primitive != AST_PRIMITIVE_INT16 &&
        element_type.primitive != AST_PRIMITIVE_INT32) {
        return true;
    }
    /* The helper returned the bytes zero-extended: treat that as a wider
     * integer and cast it, which sign-extends from the element's width. */
    if (!mr_current_block(context)) {
        return true;
    }
    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CAST;
    instruction.as.cast.dest_temp = context->unit->next_temp_index++;
    instruction.as.cast.target_type = element_type;
    instruction.as.cast.operand = *value;
    instruction.as.cast.operand.type.kind = CHECKED_TYPE_VALUE;
    instruction.as.cast.operand.type.primitive = AST_PRIMITIVE_INT64;
    instruction.as.cast.operand.type.array_depth = 0;
    if (!mr_append_instruction(mr_current_block(context), instruction)) {
        mr_set_error(context->build, expression->source_span, NULL,
                     "Out of memory while lowering a typed memory access.");
        return false;
    }
    memset(value, 0, sizeof(*value));
    value->kind = MIR_VALUE_TEMP;
    value->type = element_type;
    value->as.temp_index = instruction.as.cast.dest_temp;
    return true;
}

static bool mr_append_memory_call(MirUnitBuildContext *context,
                                  const HirExpression *expression,
                                  const char *function_name,
                                  size_t extra_argument_count,
                                  size_t element_size,
                                  MirValue *value) {
    MirInstruction instruction;
    size_t memory_index;

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CALL;
    if (!mr_value_from_global(context->build,
                              function_name,
                              expression->type,
                              &instruction.as.call.callee)) {
        return false;
    }

    instruction.as.call.has_result =
        expression->as.memory_op.kind != HIR_MEMORY_FREE &&
        expression->as.memory_op.kind != HIR_MEMORY_STORE;
    if (instruction.as.call.has_result) {
        instruction.as.call.dest_temp = context->unit->next_temp_index++;
    }

    instruction.as.call.argument_count =
        expression->as.memory_op.argument_count + extra_argument_count;
    if (instruction.as.call.argument_count > 0) {
        instruction.as.call.arguments = calloc(instruction.as.call.argument_count,
                                               sizeof(*instruction.as.call.arguments));
        if (!instruction.as.call.arguments) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                         expression->source_span,
                         NULL,
                         "Out of memory while lowering MIR memory operation.");
            return false;
        }
    }

    for (memory_index = 0;
         memory_index < expression->as.memory_op.argument_count;
         memory_index++) {
        if (!mr_lower_expression(context,
                                 expression->as.memory_op.arguments[memory_index],
                                 &instruction.as.call.arguments[memory_index])) {
            mr_instruction_free(&instruction);
            return false;
        }
        /* The value stored through ptr<T> is converted to T, and a float32
         * is written as its four bytes. */
        if (memory_index == 1 &&
            expression->as.memory_op.kind == HIR_MEMORY_STORE &&
            expression->as.memory_op.has_element_type) {
            MirValue *stored = &instruction.as.call.arguments[memory_index];

            if (!mr_coerce_expression_value(context,
                                            expression->as.memory_op.arguments[memory_index],
                                            stored,
                                            expression->as.memory_op.element_type) ||
                (mr_memory_element_is(expression, AST_PRIMITIVE_FLOAT32) &&
                 !mr_convert_through_helper(context, expression->source_span,
                                            "__calynda_float32_to_bits",
                                            mr_raw_word_type(), stored))) {
                mr_instruction_free(&instruction);
                return false;
            }
        }
    }

    if (extra_argument_count > 0) {
        char element_size_text[24];
        CheckedType int64_type;
        MirValue *extra_argument =
            &instruction.as.call.arguments[expression->as.memory_op.argument_count];

        memset(&int64_type, 0, sizeof(int64_type));
        int64_type.kind = CHECKED_TYPE_VALUE;
        int64_type.primitive = AST_PRIMITIVE_INT64;
        extra_argument->kind = MIR_VALUE_LITERAL;
        extra_argument->type = int64_type;
        extra_argument->as.literal.kind = AST_LITERAL_INTEGER;
        snprintf(element_size_text, sizeof(element_size_text), "%zu", element_size);
        extra_argument->as.literal.text = ast_copy_text(element_size_text);
        if (!extra_argument->as.literal.text) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                         expression->source_span,
                         NULL,
                         "Out of memory while lowering typed pointer operation.");
            return false;
        }
    }

    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                     expression->source_span,
                     NULL,
                     "Out of memory while lowering MIR memory operation.");
        return false;
    }

    if (instruction.as.call.has_result) {
        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = instruction.as.call.dest_temp;
        if (expression->as.memory_op.kind == HIR_MEMORY_DEREF) {
            return mr_normalize_loaded_value(context, expression, value);
        }
    } else {
        value->kind = MIR_VALUE_INVALID;
        value->type = expression->type;
    }
    return true;
}

bool mr_lower_memory_op_expression(MirUnitBuildContext *context,
                                   const HirExpression *expression,
                                   MirValue *value) {
    const char *function_name;
    const char *stackalloc_cleanup_name;
    MirValue argument_value;
    MirValue callee_value;
    size_t element_size;
    size_t extra_argument_count;
    bool use_bounds_checks;
    bool is_mmio;

    is_mmio = expression->as.memory_op.is_mmio;
    use_bounds_checks = !is_mmio &&
        (context->in_checked_manual || expression->as.memory_op.is_checked_ptr);
    element_size = expression->as.memory_op.element_size;
    extra_argument_count = 0;

    if (expression->as.memory_op.kind == HIR_MEMORY_CLEANUP) {
        if (!mr_lower_expression(context, expression->as.memory_op.arguments[0], &argument_value)) {
            return false;
        }
        /* cleanup(pointer, free) calls free directly: no function value is
         * built, so it also works where there are no closures (boot). */
        if (!(expression->as.memory_op.cleanup_with_free
                  ? mr_value_from_global(context->build,
                                         use_bounds_checks ? "__calynda_bc_free" : "free",
                                         mr_checked_type_void_value(),
                                         &callee_value)
                  : mr_lower_callee(context, expression->as.memory_op.arguments[1],
                                    &callee_value))) {
            mr_value_free(&argument_value);
            return false;
        }

        if (!mr_register_manual_cleanup(context,
                        &argument_value,
                        &callee_value,
                        expression->as.memory_op.cleanup_with_free ||
                            mr_expression_names_function_unit(
                                context, expression->as.memory_op.arguments[1]),
                        expression->source_span,
                        value)) {
            mr_value_free(&argument_value);
            mr_value_free(&callee_value);
            return false;
        }

        mr_value_free(&argument_value);
        mr_value_free(&callee_value);
        return true;
    }

    switch (expression->as.memory_op.kind) {
    case HIR_MEMORY_MALLOC:
        function_name = use_bounds_checks ? "__calynda_bc_malloc" : "malloc";
        break;
    case HIR_MEMORY_CALLOC:
        function_name = use_bounds_checks ? "__calynda_bc_calloc" : "calloc";
        break;
    case HIR_MEMORY_REALLOC:
        function_name = use_bounds_checks ? "__calynda_bc_realloc" : "realloc";
        break;
    case HIR_MEMORY_FREE:
        function_name = use_bounds_checks ? "__calynda_bc_free" : "free";
        break;
    case HIR_MEMORY_ADDR:
        function_name = "__calynda_addr";
        break;
    case HIR_MEMORY_STACKALLOC:
        function_name = use_bounds_checks ? "__calynda_bc_stackalloc" : "__calynda_stackalloc";
        break;
    case HIR_MEMORY_DEREF:
        if (is_mmio) {
            if (element_size != 0 && element_size != 8) {
                function_name = "__calynda_mmio_deref_sized";
                extra_argument_count = 1;
            } else {
                function_name = "__calynda_mmio_deref";
            }
        } else if (use_bounds_checks) {
            /* The check covers exactly the bytes read, so the helper is
             * always told how many there are. */
            function_name = "__calynda_bc_deref";
            extra_argument_count = 1;
            element_size = element_size != 0 ? element_size : 8;
        } else if (element_size != 0 && element_size != 8) {
            function_name = "__calynda_deref_sized";
            extra_argument_count = 1;
        } else {
            function_name = "__calynda_deref";
        }
        break;
    case HIR_MEMORY_OFFSET:
        if (use_bounds_checks) {
            /* An untyped address moves in 8-byte words, as it does
             * without checks. */
            function_name = "__calynda_bc_offset";
            extra_argument_count = 1;
            element_size = element_size != 0 ? element_size : 8;
        } else if (element_size != 0) {
            function_name = "__calynda_offset_stride";
            extra_argument_count = 1;
        } else {
            function_name = "__calynda_offset";
        }
        break;
    case HIR_MEMORY_STORE:
        if (is_mmio) {
            if (element_size != 0 && element_size != 8) {
                function_name = "__calynda_mmio_store_sized";
                extra_argument_count = 1;
            } else {
                function_name = "__calynda_mmio_store";
            }
        } else if (use_bounds_checks) {
            function_name = "__calynda_bc_store";
            extra_argument_count = 1;
            element_size = element_size != 0 ? element_size : 8;
        } else if (element_size != 0 && element_size != 8) {
            function_name = "__calynda_store_sized";
            extra_argument_count = 1;
        } else {
            function_name = "__calynda_store";
        }
        break;
    default:
        /*
         * Unknown memory-op kind. Future/atomic/cancellation operations are
         * NOT lowered through HIR_EXPR_MEMORY_OP; they go through the normal
         * HIR_EXPR_CALL path produced by hr_make_helper_call in hir_lower_expr.c.
         * If we reach this path with an unknown kind it is a compiler bug.
         */
        mr_set_error(context->build,
                     expression->source_span,
                     NULL,
                     "Internal error: unhandled memory-op kind %d in MIR lowering.",
                     (int)expression->as.memory_op.kind);
        return false;
    }

    if (!mr_append_memory_call(context,
                               expression,
                               function_name,
                               extra_argument_count,
                               element_size,
                               value)) {
        return false;
    }

    if (expression->as.memory_op.kind != HIR_MEMORY_STACKALLOC ||
        context->manual_cleanup_depth == 0) {
        return true;
    }

    stackalloc_cleanup_name = use_bounds_checks ? "__calynda_bc_free" : "free";
    if (!mr_value_from_global(context->build,
                              stackalloc_cleanup_name,
                              mr_checked_type_void_value(),
                              &callee_value)) {
        mr_value_free(value);
        return false;
    }

    argument_value = *value;
    if (!mr_register_manual_cleanup(context,
                                    &argument_value,
                                    &callee_value,
                                    true,
                                    expression->source_span,
                                    value)) {
        mr_value_free(&callee_value);
        mr_value_free(value);
        return false;
    }

    mr_value_free(&callee_value);
    return true;
}