#include "mir_internal.h"

/* mir_expr_call.c */
bool mr_lower_call_expression(MirUnitBuildContext *context,
                              const HirExpression *expression,
                              MirValue *value);

bool mr_lower_expression(MirUnitBuildContext *context,
                         const HirExpression *expression,
                         MirValue *value) {
    MirInstruction instruction;
    MirValue left;
    MirValue right;

    if (!context || !expression || !value) {
        return false;
    }

    *value = mr_invalid_value();
    if (!mr_current_block(context)) {
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Internal error: missing current MIR block while lowering expression.");
        return false;
    }

    switch (expression->kind) {
    case HIR_EXPR_LITERAL:
        return mr_value_from_literal(context->build,
                                      &expression->as.literal,
                                      expression->type,
                                      value);

    case HIR_EXPR_TEMPLATE:
        return mr_lower_template_expression(context, expression, value);

    case HIR_EXPR_SYMBOL:
        if (expression->as.symbol.kind == SYMBOL_KIND_PARAMETER ||
            expression->as.symbol.kind == SYMBOL_KIND_LOCAL) {
            size_t local_index = mr_find_local_index(context->unit,
                                                      expression->as.symbol.symbol);

            if (local_index == (size_t)-1) {
                mr_set_error(context->build,
                              expression->source_span,
                              NULL,
                              "Internal error: missing MIR local for symbol '%s'.",
                              expression->as.symbol.name);
                return false;
            }

            if (context->unit->locals[local_index].is_cell) {
                return mr_emit_cell_read(context, local_index,
                                         expression->type,
                                         expression->source_span, value);
            }

            value->kind = MIR_VALUE_LOCAL;
            value->type = expression->type;
            value->as.local_index = local_index;
            return true;
        }

        return mr_lower_global_symbol_value(context, expression, value);

    case HIR_EXPR_BINARY:
        if (expression->as.binary.operator == AST_BINARY_OP_LOGICAL_AND ||
            expression->as.binary.operator == AST_BINARY_OP_LOGICAL_OR) {
            return mr_lower_short_circuit_binary(context, expression, value);
        }

        if (!mr_lower_expression(context, expression->as.binary.left, &left) ||
            !mr_keep_operand_value(context, expression->as.binary.left, &left,
                                   mr_expression_may_write(expression->as.binary.right)) ||
            !mr_lower_expression(context, expression->as.binary.right, &right)) {
            return false;
        }

        if (!mr_current_block(context)) {
            mr_value_free(&left);
            mr_value_free(&right);
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Internal error: missing current MIR block after lowering binary operands.");
            return false;
        }

        /* Hetero array append/prepend: arr<?> + T  or  T + arr<?> */
        if (expression->as.binary.operator == AST_BINARY_OP_ADD &&
            expression->type.kind == CHECKED_TYPE_NAMED &&
            expression->type.name != NULL &&
            strcmp(expression->type.name, "arr") == 0) {
            const char *helper_name = (
                expression->as.binary.left->type.kind == CHECKED_TYPE_NAMED &&
                expression->as.binary.left->type.name != NULL &&
                strcmp(expression->as.binary.left->type.name, "arr") == 0)
                ? "__calynda_rt_hetero_array_append"
                : "__calynda_rt_hetero_array_prepend";
            bool appending = strcmp(helper_name, "__calynda_rt_hetero_array_append") == 0;
            CheckedType dynamic_type;

            /* The new element joins an untyped array: a scalar is passed as
             * a dynamic value so the array records its real type. */
            memset(&dynamic_type, 0, sizeof(dynamic_type));
            dynamic_type.kind = CHECKED_TYPE_EXTERNAL;
            if (!mr_coerce_expression_value(context,
                                            appending ? expression->as.binary.right
                                                      : expression->as.binary.left,
                                            appending ? &right : &left,
                                            dynamic_type)) {
                mr_value_free(&left);
                mr_value_free(&right);
                return false;
            }

            memset(&instruction, 0, sizeof(instruction));
            instruction.kind = MIR_INSTR_CALL;
            instruction.as.call.has_result = true;
            instruction.as.call.dest_temp = context->unit->next_temp_index++;
            instruction.as.call.argument_count = 2;
            instruction.as.call.arguments = calloc(2, sizeof(*instruction.as.call.arguments));
            if (!instruction.as.call.arguments) {
                mr_value_free(&left);
                mr_value_free(&right);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering MIR hetero array + operator.");
                return false;
            }
            if (!mr_value_from_global(context->build, helper_name, expression->type,
                                      &instruction.as.call.callee)) {
                free(instruction.as.call.arguments);
                mr_value_free(&left);
                mr_value_free(&right);
                return false;
            }
            instruction.as.call.arguments[0] = left;
            instruction.as.call.arguments[1] = right;
            if (!mr_append_instruction(mr_current_block(context), instruction)) {
                mr_instruction_free(&instruction);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering MIR hetero array + operator.");
                return false;
            }
            value->kind = MIR_VALUE_TEMP;
            value->type = expression->type;
            value->as.temp_index = instruction.as.call.dest_temp;
            return true;
        }

        if ((expression->as.binary.operator == AST_BINARY_OP_EQUAL ||
             expression->as.binary.operator == AST_BINARY_OP_NOT_EQUAL) &&
            mr_type_is_string(left.type) && mr_type_is_string(right.type)) {
            return mr_emit_string_equality(
                context, expression->source_span, left, right,
                expression->as.binary.operator == AST_BINARY_OP_NOT_EQUAL,
                expression->type, value);
        }
        if (expression->as.binary.operator == AST_BINARY_OP_ADD &&
            mr_type_is_string(left.type) && mr_type_is_string(right.type)) {
            return mr_emit_string_concat(context, expression->source_span,
                                         left, right, expression->type, value);
        }

        memset(&instruction, 0, sizeof(instruction));
        instruction.kind = MIR_INSTR_BINARY;
        instruction.as.binary.dest_temp = context->unit->next_temp_index++;
        instruction.as.binary.operator = expression->as.binary.operator;
        instruction.as.binary.result_type = expression->type;
        instruction.as.binary.left = left;
        instruction.as.binary.right = right;
        if (!mr_append_instruction(mr_current_block(context), instruction)) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Out of memory while lowering MIR instructions.");
            return false;
        }

        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = instruction.as.binary.dest_temp;
        return true;

    case HIR_EXPR_UNARY:
        if (expression->as.unary.operator == AST_UNARY_OP_PRE_INCREMENT ||
            expression->as.unary.operator == AST_UNARY_OP_PRE_DECREMENT) {
            return mr_lower_prefix_increment(
                context,
                expression,
                value,
                expression->as.unary.operator == AST_UNARY_OP_PRE_INCREMENT);
        }
        memset(&instruction, 0, sizeof(instruction));
        instruction.kind = MIR_INSTR_UNARY;
        instruction.as.unary.dest_temp = context->unit->next_temp_index++;
        instruction.as.unary.operator = expression->as.unary.operator;
        instruction.as.unary.result_type = expression->type;
        if (!mr_lower_expression(context, expression->as.unary.operand, &instruction.as.unary.operand)) {
            return false;
        }
        if (!mr_current_block(context) ||
            !mr_append_instruction(mr_current_block(context), instruction)) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Out of memory while lowering MIR unary expressions.");
            return false;
        }
        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = instruction.as.unary.dest_temp;
        return true;

    case HIR_EXPR_CALL:
        return mr_lower_call_expression(context, expression, value);

    case HIR_EXPR_CAST:
        memset(&instruction, 0, sizeof(instruction));
        instruction.kind = MIR_INSTR_CAST;
        instruction.as.cast.dest_temp = context->unit->next_temp_index++;
        instruction.as.cast.target_type = expression->as.cast.target_type;
        if (!mr_lower_expression(context, expression->as.cast.expression, &instruction.as.cast.operand)) {
            return false;
        }
        if (expression->as.cast.expression->is_callable) {
            /* A function's recorded type is what it returns; the word being
             * converted is the function object itself. */
            memset(&instruction.as.cast.operand.type, 0,
                   sizeof(instruction.as.cast.operand.type));
            instruction.as.cast.operand.type.kind = CHECKED_TYPE_EXTERNAL;
        }
        if (!mr_current_block(context)) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Internal error: missing current MIR block after lowering cast operand.");
            return false;
        }
        if (!mr_append_instruction(mr_current_block(context), instruction)) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Out of memory while lowering MIR casts.");
            return false;
        }
        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = instruction.as.cast.dest_temp;
        return true;

    case HIR_EXPR_LAMBDA:
        return mr_lower_lambda_expression(context, expression, value);
    case HIR_EXPR_NONLOCAL_RETURN:
        /* HIR_EXPR_NONLOCAL_RETURN should only appear as a call argument;
         * it is handled specially inside mr_lower_call_expression. */
        mr_set_error(context->build, expression->source_span, NULL,
                     "Internal error: HIR_EXPR_NONLOCAL_RETURN outside of call argument position.");
        return false;
    case HIR_EXPR_ASSIGNMENT:
        return mr_lower_assignment_expression(context, expression, value);
    case HIR_EXPR_TERNARY:
        return mr_lower_ternary_expression(context, expression, value);
    case HIR_EXPR_INDEX:
        return mr_lower_index_expression(context, expression, value);
    case HIR_EXPR_MEMBER:
        return mr_lower_member_expression(context, expression, value);
    case HIR_EXPR_ARRAY_LITERAL:
        return mr_lower_array_literal(context, expression, value);
    case HIR_EXPR_DISCARD:
        value->kind = MIR_VALUE_LITERAL;
        value->type = expression->type;
        value->as.literal.kind = AST_LITERAL_NULL;
        value->as.literal.text = NULL;
        value->as.literal.bool_value = false;
        return true;
    case HIR_EXPR_POST_INCREMENT:
        return mr_lower_postfix_increment(context, expression, value, true);
    case HIR_EXPR_POST_DECREMENT:
        return mr_lower_postfix_increment(context, expression, value, false);
    case HIR_EXPR_MEMORY_OP:
        return mr_lower_memory_op_expression(context, expression, value);
    }

    return false;
}
