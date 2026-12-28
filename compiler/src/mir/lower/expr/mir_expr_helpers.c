#include "mir_internal.h"

bool mr_lower_template_part_value(MirUnitBuildContext *context,
                                  const HirExpression *expression,
                                  MirValue *value) {
    MirInstruction instruction;
    if (!context || !expression || !value) {
        return false;
    }
    if (!expression->is_callable) {
        return mr_lower_expression(context, expression, value);
    }
    if (expression->callable_signature.parameter_count != 0) {
        /* A function that needs arguments is shown as a function. Its
         * recorded type is what it returns, which is not what the word
         * holds: the word is the function object. */
        if (!mr_lower_expression(context, expression, value)) {
            return false;
        }
        memset(&value->type, 0, sizeof(value->type));
        value->type.kind = CHECKED_TYPE_EXTERNAL;
        return true;
    }

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CALL;
    if (!mr_lower_callee(context, expression, &instruction.as.call.callee)) {
        return false;
    }
    instruction.as.call.has_result = (expression->type.kind != CHECKED_TYPE_VOID);
    if (instruction.as.call.has_result) {
        instruction.as.call.dest_temp = context->unit->next_temp_index++;
    }
    if (!mr_current_block(context)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Internal error: missing current MIR block after lowering template auto-call.");
        return false;
    }
    if (!mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Out of memory while lowering MIR template auto-calls.");
        return false;
    }
    if (instruction.as.call.has_result) {
        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = instruction.as.call.dest_temp;
    } else {
        *value = mr_invalid_value();
        value->type = expression->type;
    }
    return true;
}

bool mr_type_is_string(CheckedType type) {
    return type.kind == CHECKED_TYPE_VALUE &&
           type.primitive == AST_PRIMITIVE_STRING &&
           type.array_depth == 0;
}

/*
 * `left + right` on two strings builds a new string, exactly as the template
 * `${left}${right}` would. (An integer add here would add two pointers.)
 * Takes ownership of both operands.
 */
bool mr_emit_string_concat(MirUnitBuildContext *context,
                           AstSourceSpan source_span,
                           MirValue left,
                           MirValue right,
                           CheckedType result_type,
                           MirValue *value) {
    MirInstruction instruction;

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_TEMPLATE;
    instruction.as.template_literal.dest_temp = context->unit->next_temp_index++;
    instruction.as.template_literal.parts = calloc(2, sizeof(*instruction.as.template_literal.parts));
    if (!instruction.as.template_literal.parts) {
        mr_value_free(&left);
        mr_value_free(&right);
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while lowering string concatenation.");
        return false;
    }
    instruction.as.template_literal.part_count = 2;
    instruction.as.template_literal.parts[0].kind = MIR_TEMPLATE_PART_VALUE;
    instruction.as.template_literal.parts[0].as.value = left;
    instruction.as.template_literal.parts[1].kind = MIR_TEMPLATE_PART_VALUE;
    instruction.as.template_literal.parts[1].as.value = right;
    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while lowering string concatenation.");
        return false;
    }
    value->kind = MIR_VALUE_TEMP;
    value->type = result_type;
    value->as.temp_index = instruction.as.template_literal.dest_temp;
    return true;
}

/*
 * `==` / `!=` on two strings compares contents through a runtime helper.
 * (Comparing the words would compare addresses, so two equal strings built
 * at run time would be "different".) Takes ownership of both operands.
 */
bool mr_emit_string_equality(MirUnitBuildContext *context,
                             AstSourceSpan source_span,
                             MirValue left,
                             MirValue right,
                             bool negate,
                             CheckedType result_type,
                             MirValue *value) {
    MirInstruction instruction;

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CALL;
    instruction.as.call.has_result = true;
    instruction.as.call.dest_temp = context->unit->next_temp_index++;
    instruction.as.call.argument_count = 2;
    instruction.as.call.arguments = calloc(2, sizeof(*instruction.as.call.arguments));
    if (!instruction.as.call.arguments) {
        mr_value_free(&left);
        mr_value_free(&right);
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while lowering string comparison.");
        return false;
    }
    if (!mr_value_from_global(context->build, "__calynda_rt_string_equals", result_type,
                              &instruction.as.call.callee)) {
        free(instruction.as.call.arguments);
        mr_value_free(&left);
        mr_value_free(&right);
        return false;
    }
    instruction.as.call.arguments[0] = left;
    instruction.as.call.arguments[1] = right;
    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while lowering string comparison.");
        return false;
    }
    value->kind = MIR_VALUE_TEMP;
    value->type = result_type;
    value->as.temp_index = instruction.as.call.dest_temp;

    if (negate) {
        MirInstruction invert;

        memset(&invert, 0, sizeof(invert));
        invert.kind = MIR_INSTR_UNARY;
        invert.as.unary.dest_temp = context->unit->next_temp_index++;
        invert.as.unary.operator = AST_UNARY_OP_LOGICAL_NOT;
        invert.as.unary.operand = *value;
        if (!mr_append_instruction(mr_current_block(context), invert)) {
            mr_set_error(context->build, source_span, NULL,
                         "Out of memory while lowering string comparison.");
            return false;
        }
        value->as.temp_index = invert.as.unary.dest_temp;
    }
    return true;
}

bool mr_lower_template_expression(MirUnitBuildContext *context,
                                  const HirExpression *expression,
                                  MirValue *value) {
    MirInstruction instruction;
    size_t i;
    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_TEMPLATE;
    instruction.as.template_literal.dest_temp = context->unit->next_temp_index++;
    if (expression->as.template_parts.count > 0) {
        instruction.as.template_literal.parts = calloc(expression->as.template_parts.count,
                                                       sizeof(*instruction.as.template_literal.parts));
        if (!instruction.as.template_literal.parts) {
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Out of memory while lowering MIR templates.");
            return false;
        }
    }
    instruction.as.template_literal.part_count = expression->as.template_parts.count;
    for (i = 0; i < expression->as.template_parts.count; i++) {
        instruction.as.template_literal.parts[i].kind =
            expression->as.template_parts.items[i].kind == AST_TEMPLATE_PART_TEXT
                ? MIR_TEMPLATE_PART_TEXT
                : MIR_TEMPLATE_PART_VALUE;
        if (instruction.as.template_literal.parts[i].kind == MIR_TEMPLATE_PART_TEXT) {
            instruction.as.template_literal.parts[i].as.text =
                ast_copy_text(expression->as.template_parts.items[i].as.text);
            if (!instruction.as.template_literal.parts[i].as.text) {
                mr_instruction_free(&instruction);
                mr_set_error(context->build,
                              expression->source_span,
                              NULL,
                              "Out of memory while lowering MIR templates.");
                return false;
            }
        } else {
            /* A later part that calls or assigns must not change what an
             * earlier ${variable} prints. */
            bool later_may_write = false;
            size_t later;

            for (later = i + 1; later < expression->as.template_parts.count; later++) {
                const HirTemplatePart *part = &expression->as.template_parts.items[later];

                if (part->kind == AST_TEMPLATE_PART_EXPRESSION &&
                    (part->as.expression->is_callable ||
                     mr_expression_may_write(part->as.expression))) {
                    later_may_write = true;
                    break;
                }
            }
            if (!mr_lower_template_part_value(context,
                                              expression->as.template_parts.items[i].as.expression,
                                              &instruction.as.template_literal.parts[i].as.value) ||
                !mr_keep_operand_value(context,
                                       expression->as.template_parts.items[i].as.expression,
                                       &instruction.as.template_literal.parts[i].as.value,
                                       later_may_write)) {
                mr_instruction_free(&instruction);
                return false;
            }
        }
    }
    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Out of memory while lowering MIR templates.");
        return false;
    }
    value->kind = MIR_VALUE_TEMP;
    value->type = expression->type;
    value->as.temp_index = instruction.as.template_literal.dest_temp;
    return true;
}

bool mr_lower_member_expression(MirUnitBuildContext *context,
                                const HirExpression *expression,
                                MirValue *value) {
    MirInstruction instruction;
    const char *union_name = NULL;
    const char *variant_name = NULL;
    const char *member = expression->as.member.member;
    /* Non-payload union variant: Option.None → union_new with no payload */
    if (!expression->is_callable &&
        mr_is_union_variant_member(expression, &union_name, &variant_name)) {
        size_t variant_index = 0;
        size_t variant_count = 0;
        if (!mr_find_hir_union_variant(context->build, union_name, variant_name,
                                    &variant_index, &variant_count)) {
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Internal error: union variant '%s.%s' not found in HIR.",
                          union_name, variant_name);
            return false;
        }
        memset(&instruction, 0, sizeof(instruction));
        instruction.as.union_new.dest_temp = context->unit->next_temp_index++;
        instruction.as.union_new.variant_index = variant_index;
        instruction.as.union_new.has_payload = false;
        if (!mr_init_union_new_instruction(context->build,
                                           &instruction,
                                           union_name,
                                           expression->source_span)) {
            mr_instruction_free(&instruction);
            return false;
        }
        if (!mr_current_block(context) ||
            !mr_append_instruction(mr_current_block(context), instruction)) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                          expression->source_span,
                          NULL,
                          "Out of memory while lowering MIR union variant.");
            return false;
        }
        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = instruction.as.union_new.dest_temp;
        return true;
    }

    if ((strcmp(member, "tag") == 0 || strcmp(member, "payload") == 0) &&
        expression->as.member.target->type.kind == CHECKED_TYPE_NAMED &&
        expression->as.member.target->type.name &&
        mr_find_hir_union_decl(context->build,
                               expression->as.member.target->type.name)) {
        MirValue *target_value;
        size_t dest_temp;
        memset(&instruction, 0, sizeof(instruction));
        if (strcmp(member, "tag") == 0) {
            instruction.kind = MIR_INSTR_UNION_GET_TAG;
            target_value = &instruction.as.union_get_tag.target;
            dest_temp = instruction.as.union_get_tag.dest_temp = context->unit->next_temp_index++;
        } else {
            instruction.kind = MIR_INSTR_UNION_GET_PAYLOAD;
            target_value = &instruction.as.union_get_payload.target;
            dest_temp = instruction.as.union_get_payload.dest_temp = context->unit->next_temp_index++;
        }
        if (!mr_lower_expression(context, expression->as.member.target, target_value)) {
            return false;
        }
        if (!mr_current_block(context) ||
            !mr_append_instruction(mr_current_block(context), instruction)) {
            mr_instruction_free(&instruction);
            mr_set_error(context->build,
                         expression->source_span,
                         NULL,
                         "Out of memory while lowering MIR union access.");
            return false;
        }
        value->kind = MIR_VALUE_TEMP;
        value->type = expression->type;
        value->as.temp_index = dest_temp;
        return true;
    }

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_MEMBER;
    instruction.as.member.dest_temp = context->unit->next_temp_index++;
    if (!mr_lower_expression(context, expression->as.member.target, &instruction.as.member.target)) {
        return false;
    }
    instruction.as.member.member = ast_copy_text(expression->as.member.member);
    if (!instruction.as.member.member) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Out of memory while lowering MIR member expressions.");
        return false;
    }
    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Out of memory while lowering MIR member expressions.");
        return false;
    }
    value->kind = MIR_VALUE_TEMP;
    value->type = expression->type;
    value->as.temp_index = instruction.as.member.dest_temp;
    return true;
}

bool mr_lower_index_expression(MirUnitBuildContext *context,
                               const HirExpression *expression,
                               MirValue *value) {
    MirInstruction instruction;
    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_INDEX_LOAD;
    instruction.as.index_load.dest_temp = context->unit->next_temp_index++;
    if (!mr_lower_expression(context, expression->as.index.target, &instruction.as.index_load.target) ||
        !mr_keep_operand_value(context, expression->as.index.target,
                               &instruction.as.index_load.target,
                               mr_expression_may_write(expression->as.index.index)) ||
        !mr_lower_expression(context, expression->as.index.index, &instruction.as.index_load.index)) {
        mr_instruction_free(&instruction);
        return false;
    }
    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build,
                      expression->source_span,
                      NULL,
                      "Out of memory while lowering MIR index expressions.");
        return false;
    }
    value->kind = MIR_VALUE_TEMP;
    value->type = expression->type;
    value->as.temp_index = instruction.as.index_load.dest_temp;
    return true;
}


/* A static type whose word is the number itself: integers, floats, bool,
 * char, and raw addresses. */
static bool mr_type_is_plain_scalar(CheckedType type) {
    if (type.array_depth != 0) {
        return false;
    }
    if (type.kind == CHECKED_TYPE_VALUE) {
        return type.primitive != AST_PRIMITIVE_STRING;
    }
    return type.kind == CHECKED_TYPE_NAMED && type.name != NULL &&
           (strcmp(type.name, "ptr") == 0 || strcmp(type.name, "mmio") == 0);
}

static bool mr_type_is_float(CheckedType type) {
    return type.kind == CHECKED_TYPE_VALUE && type.array_depth == 0 &&
           ast_primitive_is_float(type.primitive);
}

/*
 * An integer and a float have different representations, as do the two
 * float widths in precision, so a value moving between them is converted.
 * (Integers of different widths share one representation.)
 */
static bool mr_types_need_float_conversion(CheckedType source, CheckedType target) {
    if (source.kind != CHECKED_TYPE_VALUE || target.kind != CHECKED_TYPE_VALUE ||
        source.array_depth != 0 || target.array_depth != 0 ||
        source.primitive == AST_PRIMITIVE_STRING || target.primitive == AST_PRIMITIVE_STRING ||
        source.primitive == target.primitive) {
        return false;
    }
    if (mr_type_is_float(source) && mr_type_is_float(target)) {
        return target.primitive == AST_PRIMITIVE_FLOAT32;
    }
    return mr_type_is_float(source) || mr_type_is_float(target);
}

/*
 * Converts `value` where it crosses between a scalar static type and
 * `external`. A scalar entering an untyped slot is boxed so it keeps its
 * type; a dynamic value entering a scalar slot is unboxed. Every other
 * combination needs no code and leaves `value` untouched.
 */
bool mr_coerce_value(MirUnitBuildContext *context,
                     AstSourceSpan source_span,
                     MirValue *value,
                     CheckedType target_type) {
    MirInstruction instruction;
    bool to_dynamic;
    bool from_dynamic;

    if (!context || !value || value->kind == MIR_VALUE_INVALID) {
        return true;
    }
    to_dynamic = target_type.kind == CHECKED_TYPE_EXTERNAL && mr_type_is_plain_scalar(value->type);
    from_dynamic = value->type.kind == CHECKED_TYPE_EXTERNAL &&
                   mr_type_is_plain_scalar(target_type);
    if (!to_dynamic && !from_dynamic &&
        !mr_types_need_float_conversion(value->type, target_type)) {
        return true;
    }
    if (!mr_current_block(context)) {
        mr_set_error(context->build, source_span, NULL,
                     "Internal error: missing current MIR block while converting a value.");
        return false;
    }

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CAST;
    instruction.as.cast.dest_temp = context->unit->next_temp_index++;
    instruction.as.cast.target_type = target_type;
    instruction.as.cast.operand = *value;
    if (!mr_append_instruction(mr_current_block(context), instruction)) {
        mr_set_error(context->build, source_span, NULL,
                     "Out of memory while converting a value.");
        return false;
    }
    memset(value, 0, sizeof(*value));
    value->kind = MIR_VALUE_TEMP;
    value->type = target_type;
    value->as.temp_index = instruction.as.cast.dest_temp;
    return true;
}

/*
 * mr_coerce_value for a value lowered from `source`. A callable expression
 * is left alone: its static type names what it returns, not what it is.
 */
bool mr_coerce_expression_value(MirUnitBuildContext *context,
                                const HirExpression *source,
                                MirValue *value,
                                CheckedType target_type) {
    if (!source || source->is_callable || source->kind == HIR_EXPR_LAMBDA) {
        return true;
    }
    return mr_coerce_value(context, source->source_span, value, target_type);
}

/* ---- Left-to-right evaluation ----------------------------------------- */

/*
 * True if evaluating `expression` can change a variable: it calls
 * something, assigns, or increments. Building a lambda does not run it.
 */
bool mr_expression_may_write(const HirExpression *expression) {
    size_t i;

    if (!expression) {
        return false;
    }
    switch (expression->kind) {
    case HIR_EXPR_LITERAL:
    case HIR_EXPR_SYMBOL:
    case HIR_EXPR_LAMBDA:
    case HIR_EXPR_DISCARD:
        return false;
    case HIR_EXPR_TEMPLATE:
        for (i = 0; i < expression->as.template_parts.count; i++) {
            const HirTemplatePart *part = &expression->as.template_parts.items[i];

            if (part->kind == AST_TEMPLATE_PART_EXPRESSION &&
                (part->as.expression->is_callable ||
                 mr_expression_may_write(part->as.expression))) {
                return true;
            }
        }
        return false;
    case HIR_EXPR_TERNARY:
        return mr_expression_may_write(expression->as.ternary.condition) ||
               mr_expression_may_write(expression->as.ternary.then_branch) ||
               mr_expression_may_write(expression->as.ternary.else_branch);
    case HIR_EXPR_BINARY:
        return mr_expression_may_write(expression->as.binary.left) ||
               mr_expression_may_write(expression->as.binary.right);
    case HIR_EXPR_UNARY:
        return expression->as.unary.operator == AST_UNARY_OP_PRE_INCREMENT ||
               expression->as.unary.operator == AST_UNARY_OP_PRE_DECREMENT ||
               mr_expression_may_write(expression->as.unary.operand);
    case HIR_EXPR_INDEX:
        return mr_expression_may_write(expression->as.index.target) ||
               mr_expression_may_write(expression->as.index.index);
    case HIR_EXPR_MEMBER:
        return mr_expression_may_write(expression->as.member.target);
    case HIR_EXPR_CAST:
        return mr_expression_may_write(expression->as.cast.expression);
    case HIR_EXPR_ARRAY_LITERAL:
        return mr_expressions_may_write(expression->as.array_literal.elements,
                                        expression->as.array_literal.element_count);
    case HIR_EXPR_ASSIGNMENT:
    case HIR_EXPR_CALL:
    case HIR_EXPR_POST_INCREMENT:
    case HIR_EXPR_POST_DECREMENT:
    case HIR_EXPR_MEMORY_OP:
    case HIR_EXPR_NONLOCAL_RETURN:
        return true;
    }
    return true;
}

bool mr_expressions_may_write(HirExpression *const *expressions, size_t count) {
    size_t i;

    for (i = 0; i < count; i++) {
        if (mr_expression_may_write(expressions[i])) {
            return true;
        }
    }
    return false;
}

/*
 * Operands are evaluated left to right. A variable used as an operand is
 * normally read where the instruction uses it, which is too late if an
 * operand to its right changes the variable first: in `total + bump()`,
 * `total` must be read before bump() runs. When `later_may_write` says
 * that can happen, the variable's value is copied now.
 */
bool mr_keep_operand_value(MirUnitBuildContext *context,
                           const HirExpression *source,
                           MirValue *value,
                           bool later_may_write) {
    size_t copy_index = 0;
    CheckedType type;

    if (!later_may_write || !context || !source || !value ||
        source->kind != HIR_EXPR_SYMBOL || source->is_callable) {
        return true;
    }
    if (value->kind == MIR_VALUE_LOCAL) {
        if (value->as.local_index < context->unit->local_count &&
            context->unit->locals[value->as.local_index].is_final) {
            return true;
        }
    } else if (value->kind == MIR_VALUE_GLOBAL) {
        if (source->as.symbol.symbol && source->as.symbol.symbol->is_final) {
            return true;
        }
    } else {
        return true;
    }

    type = value->type;
    if (!mr_append_synthetic_local(context, "operand", type, source->source_span, &copy_index) ||
        !mr_append_store_local_instruction(context, copy_index, *value, source->source_span)) {
        return false;
    }
    memset(value, 0, sizeof(*value));
    value->kind = MIR_VALUE_LOCAL;
    value->type = type;
    value->as.local_index = copy_index;
    return true;
}

/* ---- Top-level functions as callees and as values ---------------------- */

/* True if `symbol` is a top-level function compiled as its own unit. */
static bool mr_symbol_is_function_unit(const MirBuildContext *build, const Symbol *symbol) {
    size_t i;

    if (!build || !build->hir_program || !symbol) {
        return false;
    }
    for (i = 0; i < build->hir_program->top_level_count; i++) {
        const HirTopLevelDecl *decl = build->hir_program->top_level_decls[i];

        if (decl->kind == HIR_TOP_LEVEL_BINDING && decl->as.binding.symbol == symbol) {
            return mr_top_level_binding_uses_lambda_unit(decl);
        }
        if (decl->kind == HIR_TOP_LEVEL_ASM && decl->as.asm_decl.symbol == symbol) {
            return true;
        }
    }
    return false;
}

static bool mr_expression_names_global(const HirExpression *expression) {
    return expression->kind == HIR_EXPR_SYMBOL &&
           expression->as.symbol.kind != SYMBOL_KIND_PARAMETER &&
           expression->as.symbol.kind != SYMBOL_KIND_LOCAL;
}

/* True when the expression is the name of a top-level function. */
bool mr_expression_names_function_unit(const MirUnitBuildContext *context,
                                       const HirExpression *expression) {
    return context && expression && mr_expression_names_global(expression) &&
           mr_symbol_is_function_unit(context->build, expression->as.symbol.symbol);
}

/*
 * Lowers the function being called. A top-level function called by name
 * stays a reference to its unit, so the call is direct. A top-level
 * variable that holds a function is not a unit: its value is read first
 * and the call goes through that.
 */
bool mr_lower_callee(MirUnitBuildContext *context,
                     const HirExpression *expression,
                     MirValue *value) {
    if (mr_expression_names_global(expression) &&
        expression->as.symbol.kind == SYMBOL_KIND_TOP_LEVEL_BINDING &&
        !mr_symbol_is_function_unit(context->build, expression->as.symbol.symbol)) {
        MirValue held;
        size_t copy_index = 0;

        if (!mr_value_from_global(context->build,
                                  mr_hir_symbol_global_name(&expression->as.symbol),
                                  expression->type,
                                  &held) ||
            !mr_append_synthetic_local(context, "callee", held.type,
                                       expression->source_span, &copy_index) ||
            !mr_append_store_local_instruction(context, copy_index, held,
                                               expression->source_span)) {
            return false;
        }
        memset(value, 0, sizeof(*value));
        value->kind = MIR_VALUE_LOCAL;
        value->type = held.type;
        value->as.local_index = copy_index;
        return true;
    }
    if (mr_expression_names_global(expression)) {
        return mr_value_from_global(context->build,
                                    mr_hir_symbol_global_name(&expression->as.symbol),
                                    expression->type,
                                    value);
    }
    return mr_lower_expression(context, expression, value);
}

/*
 * Lowers a name used as a value. A top-level function is a unit of code,
 * not a stored object, so using it as a value (assigning it, passing it,
 * returning it) builds a closure over the unit with nothing captured.
 */
bool mr_lower_global_symbol_value(MirUnitBuildContext *context,
                                  const HirExpression *expression,
                                  MirValue *value) {
    const char *global_name = mr_hir_symbol_global_name(&expression->as.symbol);
    MirInstruction instruction;

    if (!mr_symbol_is_function_unit(context->build, expression->as.symbol.symbol)) {
        return mr_value_from_global(context->build, global_name, expression->type, value);
    }

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CLOSURE;
    instruction.as.closure.dest_temp = context->unit->next_temp_index++;
    instruction.as.closure.unit_name = ast_copy_text(global_name);
    if (!instruction.as.closure.unit_name) {
        mr_set_error(context->build, expression->source_span, NULL,
                     "Out of memory while lowering a function value.");
        return false;
    }
    if (!mr_current_block(context) ||
        !mr_append_instruction(mr_current_block(context), instruction)) {
        mr_instruction_free(&instruction);
        mr_set_error(context->build, expression->source_span, NULL,
                     "Out of memory while lowering a function value.");
        return false;
    }
    value->kind = MIR_VALUE_TEMP;
    value->type = expression->type;
    value->as.temp_index = instruction.as.closure.dest_temp;
    return true;
}
