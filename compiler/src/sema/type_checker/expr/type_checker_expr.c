#include "type_checker_internal.h"

static bool tc_assignment_target_declared_array_shape(TypeChecker *checker,
                                                      const AstExpression *expression,
                                                      const AstType **declared_type_out,
                                                      size_t *consumed_dimensions_out) {
    const AstType *declared_type;
    size_t consumed_dimensions;

    if (declared_type_out) {
        *declared_type_out = NULL;
    }
    if (consumed_dimensions_out) {
        *consumed_dimensions_out = 0;
    }
    if (!checker || !expression) {
        return false;
    }

    switch (expression->kind) {
    case AST_EXPR_IDENTIFIER:
        {
            const Symbol *symbol = symbol_table_resolve_identifier(checker->symbols,
                                                                   expression);

            if (!symbol || !symbol->declared_type ||
                symbol->declared_type->dimension_count == 0) {
                return false;
            }
            if (declared_type_out) {
                *declared_type_out = symbol->declared_type;
            }
            return true;
        }

    case AST_EXPR_INDEX:
        if (!tc_assignment_target_declared_array_shape(checker,
                                                       expression->as.index.target,
                                                       &declared_type,
                                                       &consumed_dimensions)) {
            return false;
        }
        if (!declared_type || consumed_dimensions >= declared_type->dimension_count) {
            return false;
        }
        if (declared_type_out) {
            *declared_type_out = declared_type;
        }
        if (consumed_dimensions_out) {
            *consumed_dimensions_out = consumed_dimensions + 1;
        }
        return true;

    default:
        return false;
    }
}

static bool tc_template_part_has_non_empty_text(const AstTemplatePart *part) {
    return part && part->kind == AST_TEMPLATE_PART_TEXT &&
           part->as.text && part->as.text[0] != '\0';
}

static bool tc_template_part_is_zero_arg_callable(const TypeCheckInfo *info) {
    return info && info->is_callable && info->parameters && info->parameters->count == 0;
}

static bool tc_in_strong_template_context(const TypeChecker *checker) {
    return checker && (checker->current_boot_context ||
                       checker->manual_context_depth > 0 ||
                       type_checker_get_global_size_focus());
}

const TypeCheckInfo *tc_check_expression(TypeChecker *checker,
                                         const AstExpression *expression) {
    TypeCheckInfo info;
    const TypeCheckInfo *cached_info;

    if (!checker || !expression) {
        return NULL;
    }

    cached_info = type_checker_get_expression_info(checker, expression);
    if (cached_info) {
        return cached_info;
    }

    info = tc_type_check_info_make(tc_checked_type_invalid());

    switch (expression->kind) {
    case AST_EXPR_LITERAL:
        switch (expression->as.literal.kind) {
        case AST_LITERAL_INTEGER:
            {
                CheckedType literal_type;

                if (!tc_integer_literal_type(expression->as.literal.as.text, &literal_type)) {
                    tc_set_error_at(checker,
                                    expression->source_span,
                                    NULL,
                                    "Integer literal %s is out of range: it does not fit in 64 bits.",
                                    expression->as.literal.as.text
                                        ? expression->as.literal.as.text
                                        : "?");
                    return NULL;
                }
                info = tc_type_check_info_make(literal_type);
            }
            break;
        case AST_LITERAL_FLOAT:
            info = tc_type_check_info_make(tc_checked_type_value(AST_PRIMITIVE_FLOAT64, 0));
            break;
        case AST_LITERAL_BOOL:
            info = tc_type_check_info_make(tc_checked_type_value(AST_PRIMITIVE_BOOL, 0));
            break;
        case AST_LITERAL_CHAR:
            info = tc_type_check_info_make(tc_checked_type_value(AST_PRIMITIVE_CHAR, 0));
            break;
        case AST_LITERAL_STRING:
        case AST_LITERAL_TEMPLATE:
            if (expression->as.literal.kind == AST_LITERAL_TEMPLATE) {
                size_t expression_part_count = 0;
                bool has_non_empty_text = false;
                bool single_expression_auto_call = false;
                bool strong_context;
                size_t i;

                for (i = 0; i < expression->as.literal.as.template_parts.count; i++) {
                    const AstTemplatePart *part =
                        &expression->as.literal.as.template_parts.items[i];

                    if (tc_template_part_has_non_empty_text(part)) {
                        has_non_empty_text = true;
                    }

                    if (part->kind == AST_TEMPLATE_PART_EXPRESSION) {
                        const TypeCheckInfo *part_info = tc_check_expression(checker,
                                                                             part->as.expression);

                        expression_part_count++;
                        if (!part_info) {
                            return NULL;
                        }
                        if (part_info->is_callable &&
                            part_info->parameters &&
                            part_info->parameters->count == 0 &&
                            part_info->callable_return_type.kind == CHECKED_TYPE_VOID) {
                            tc_set_error_at(
                                checker,
                                part->as.expression->source_span,
                                NULL,
                                "Template interpolation cannot auto-call a zero-argument callable returning void.");
                            return NULL;
                        }
                        if (tc_type_check_source_type(part_info).kind == CHECKED_TYPE_VOID) {
                            tc_set_error_at(checker,
                                            part->as.expression->source_span,
                                            NULL,
                                            "Template interpolation cannot use a void expression.");
                            return NULL;
                        }

                        if (expression_part_count == 1) {
                            single_expression_auto_call =
                                tc_template_part_is_zero_arg_callable(part_info);
                        }
                    }
                }
                strong_context = tc_in_strong_template_context(checker);
                if (expression_part_count > 0) {
                    bool is_simple_hosted_single_expression =
                        expression_part_count == 1 &&
                        !has_non_empty_text &&
                        !single_expression_auto_call &&
                        !strong_context;

                    if (strong_context) {
                        tc_set_performance_advisory_at(
                            checker,
                            expression->source_span,
                            NULL,
                            "Template literals in boot, manual, or size-focused code build strings through runtime helpers and may allocate. Prefer plain strings, explicit casts, or cached values on this path.");
                    } else if (!is_simple_hosted_single_expression) {
                        tc_set_performance_advisory_at(
                            checker,
                            expression->source_span,
                            NULL,
                            "Complex template literals may still build strings through runtime helpers and may allocate. Prefer plain strings or simple `${value}` forms in hot code.");
                    }
                }
            }
            info = tc_type_check_info_make(tc_checked_type_value(AST_PRIMITIVE_STRING, 0));
            break;
        case AST_LITERAL_NULL:
            info = tc_type_check_info_make(tc_checked_type_null());
            break;
        }
        break;

    case AST_EXPR_IDENTIFIER:
        {
            const Symbol *symbol = symbol_table_resolve_identifier(checker->symbols, expression);
            const OverloadSet *overload_set =
                symbol_table_resolve_overload_set(checker->symbols, expression);

            if (!symbol) {
                if (overload_set) {
                    tc_set_error_at(checker,
                                    expression->source_span,
                                    &overload_set->declaration_span,
                                    "Overload set '%s' cannot be used as a value.",
                                    expression->as.identifier
                                        ? expression->as.identifier
                                        : "<unknown>");
                    return NULL;
                }
                if (expression->as.identifier &&
                    strcmp(expression->as.identifier, "Mutex") == 0) {
                    info = tc_type_check_info_make(tc_checked_type_named("Mutex", 0, 0));
                    break;
                }
                if (expression->as.identifier &&
                    strcmp(expression->as.identifier, "Thread") == 0) {
                    info = tc_type_check_info_make(tc_checked_type_named("Thread", 0, 0));
                    break;
                }
                if (expression->as.identifier &&
                    strcmp(expression->as.identifier, "Future") == 0) {
                    info = tc_type_check_info_make(tc_checked_type_named("Future", 1, 0));
                    break;
                }
                if (expression->as.identifier &&
                    strcmp(expression->as.identifier, "Atomic") == 0) {
                    info = tc_type_check_info_make(tc_checked_type_named("Atomic", 1, 0));
                    break;
                }
                tc_set_error_at(checker,
                                expression->source_span,
                                NULL,
                                "Unresolved identifier '%s'.",
                                expression->as.identifier ? expression->as.identifier : "<unknown>");
                return NULL;
            }

            if (!tc_validate_internal_access(checker, expression, symbol)) {
                return NULL;
            }
            if (!tc_require_direct_stdlib_call(checker, expression)) {
                return NULL;
            }

            cached_info = tc_resolve_symbol_info(checker, symbol);
            if (!cached_info) {
                return NULL;
            }

            info = *cached_info;
        }
        break;

    case AST_EXPR_LAMBDA:
        return tc_check_lambda_expression(checker, expression, NULL, NULL, NULL, false);

    case AST_EXPR_ASSIGNMENT:
        {
            const TypeCheckInfo *target_info;
            const TypeCheckInfo *value_info;
            const Symbol *target_symbol = NULL;
            const AstType *target_declared_type = NULL;
            CheckedType source_type;
            bool assignable;
            size_t target_consumed_dimensions = 0;
            bool has_target_declared_array_shape = false;

            target_info = tc_check_expression(checker, expression->as.assignment.target);
            if (!target_info) {
                return NULL;
            }

            if (!tc_check_lambda_for_function_type(checker,
                                                   expression->as.assignment.value,
                                                   tc_type_check_source_type(target_info))) {
                return NULL;
            }
            value_info = tc_check_expression(checker, expression->as.assignment.value);
            if (!value_info) {
                return NULL;
            }

            if (!tc_expression_is_assignment_target(checker,
                                                    expression->as.assignment.target,
                                                    &target_symbol)) {
                if (expression->as.assignment.target->kind == AST_EXPR_INDEX) {
                    const TypeCheckInfo *indexed_target_info = type_checker_get_expression_info(
                        checker, expression->as.assignment.target->as.index.target);

                    if (indexed_target_info && tc_checked_type_is_hetero_array(
                            tc_type_check_source_type(indexed_target_info))) {
                        tc_set_error_at(checker,
                                        expression->as.assignment.target->source_span,
                                        NULL,
                                        "Heterogeneous arrays are shape-locked after literal construction and do not support indexed writes.");
                        return NULL;
                    }
                }
                const AstSourceSpan *related_span = NULL;

                if (target_symbol && tc_source_span_is_valid(target_symbol->declaration_span)) {
                    related_span = &target_symbol->declaration_span;
                }

                if (expression->as.assignment.target->kind == AST_EXPR_MEMBER) {
                    tc_set_error_at(checker,
                                    expression->as.assignment.target->source_span,
                                    NULL,
                                    "Cannot assign to member '%s': members are read-only. Change an array element with values[i] = x, and an Atomic with store().",
                                    expression->as.assignment.target->as.member.member);
                    return NULL;
                }
                tc_set_error_at(checker,
                                expression->as.assignment.target->source_span,
                                related_span,
                                "Operator '%s' requires an assignable target.",
                                tc_assignment_operator_name(expression->as.assignment.operator));
                return NULL;
            }

            if (target_symbol && target_symbol->is_final) {
                tc_set_error_at(checker,
                                expression->as.assignment.target->source_span,
                                &target_symbol->declaration_span,
                                "Cannot assign to final symbol '%s'.",
                                target_symbol->name ? target_symbol->name : "<anonymous>");
                return NULL;
            }

            if (!tc_check_function_declaration_not_replaced(checker,
                                                            expression->as.assignment.target,
                                                            target_symbol,
                                                            "assign to")) {
                return NULL;
            }

            /* Discard target accepts any value without type checking. */
            if (expression->as.assignment.target->kind == AST_EXPR_DISCARD) {
                info = *value_info;
                break;
            }

            source_type = tc_type_check_source_type(value_info);
            if (expression->as.assignment.operator == AST_ASSIGN_OP_ASSIGN &&
                target_symbol) {
                has_target_declared_array_shape = tc_assignment_target_declared_array_shape(
                    checker,
                    expression->as.assignment.target,
                    &target_declared_type,
                    &target_consumed_dimensions);
                if (has_target_declared_array_shape &&
                    !tc_validate_sized_array_assignment(
                        checker,
                        target_declared_type,
                        target_consumed_dimensions,
                        expression->as.assignment.value,
                        &target_symbol->declaration_span,
                        symbol_kind_name(target_symbol->kind),
                        target_symbol->name ? target_symbol->name : "<anonymous>")) {
                    return NULL;
                }
            }
            if (expression->as.assignment.operator == AST_ASSIGN_OP_ASSIGN) {
                assignable = (value_info->is_callable && source_type.kind == CHECKED_TYPE_EXTERNAL) ||
                             tc_checked_type_assignable(target_info->type, source_type);
            } else {
                AstBinaryOperator binary_operator;
                CheckedType result_type;

                if (!tc_map_compound_assignment(expression->as.assignment.operator, &binary_operator) ||
                    !tc_check_binary_operator(checker,
                                              expression,
                                              binary_operator,
                                              target_info->type,
                                              source_type,
                                              &result_type)) {
                    return NULL;
                }

                assignable = tc_checked_type_assignable(target_info->type, result_type);
            }

            if (!assignable) {
                char source_text[64];
                char target_text[128];

                checked_type_to_string(source_type, source_text, sizeof(source_text));
                if (!(has_target_declared_array_shape &&
                      tc_ast_type_slice_to_string(target_declared_type,
                                                  target_consumed_dimensions,
                                                  target_text,
                                                  sizeof(target_text)))) {
                    checked_type_to_string(target_info->type, target_text, sizeof(target_text));
                }
                tc_set_error_at(checker,
                                expression->as.assignment.value->source_span,
                                &expression->as.assignment.target->source_span,
                                "Operator '%s' cannot assign %s to %s.",
                                tc_assignment_operator_name(expression->as.assignment.operator),
                                source_text,
                                target_text);
                return NULL;
            }
            if (expression->as.assignment.operator == AST_ASSIGN_OP_ASSIGN &&
                !tc_check_integer_conversion(checker,
                                             target_info->type,
                                             source_type,
                                             expression->as.assignment.value)) {
                return NULL;
            }

            info = *value_info;
            info.type = target_info->type;
            if (value_info->is_callable) {
                info.callable_return_type = target_info->type;
            }
        }
        break;

    default:
        return tc_check_expression_ext(checker, expression);
    }

    return tc_store_expression_info(checker, expression, info);
}
