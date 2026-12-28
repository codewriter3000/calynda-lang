#include "type_checker_internal.h"
#include "../../../surface/builtins.h"

static bool tc_checked_type_is_named_type(CheckedType type, const char *name) {
    return type.kind == CHECKED_TYPE_NAMED &&
           type.array_depth == 0 &&
           type.name != NULL &&
           strcmp(type.name, name) == 0;
}

static const AstExpression *tc_strip_grouping_expression(const AstExpression *expression);

static void tc_maybe_emit_external_call_performance_warning(TypeChecker *checker,
                                                            const AstExpression *expression) {
    const AstExpression *callee;

    if (!checker || !expression || expression->kind != AST_EXPR_CALL) {
        return;
    }

    callee = tc_strip_grouping_expression(expression->as.call.callee);
    if (tc_stdlib_builtin_name(checker, callee)) {
        /* print/input compile to direct calls. */
        return;
    }
    if (callee && callee->kind == AST_EXPR_IDENTIFIER && callee->as.identifier) {
        tc_set_performance_warning_at(
            checker,
            callee->source_span,
            NULL,
            "Dynamic callable dispatch through external-typed value '%s' cannot use a direct call and will route through runtime helper dispatch. Prefer a statically typed callable when performance matters.",
            callee->as.identifier);
        return;
    }

    tc_set_performance_warning_at(
        checker,
        expression->as.call.callee->source_span,
        NULL,
        "Dynamic callable dispatch through an external-typed value cannot use a direct call and will route through runtime helper dispatch. Prefer a statically typed callable when performance matters.");
}

static const AstExpression *tc_strip_grouping_expression(const AstExpression *expression) {
    while (expression && expression->kind == AST_EXPR_GROUPING) {
        expression = expression->as.grouping.inner;
    }
    return expression;
}

static bool tc_identifier_has_symbol_or_overload_resolution(const TypeChecker *checker,
                                                            const AstExpression *identifier) {
    if (!checker || !identifier) {
        return false;
    }

    return symbol_table_resolve_identifier(checker->symbols, identifier) != NULL ||
           symbol_table_resolve_overload_set(checker->symbols, identifier) != NULL;
}

static bool tc_callable_parameters_accept_arity(const AstParameterList *parameters,
                                                size_t argument_count,
                                                size_t *required_count_out) {
    size_t required_count = 0;
    size_t maximum_count = 0;
    size_t i;

    if (!parameters) {
        if (required_count_out) {
            *required_count_out = 0;
        }
        return argument_count == 0;
    }

    maximum_count = parameters->count;
    if (parameters->count > 0 &&
        parameters->items[parameters->count - 1].is_varargs) {
        maximum_count = (size_t)-1;
    }

    for (i = 0; i < parameters->count; i++) {
        if (parameters->items[i].is_varargs) {
            break;
        }
        if (!parameters->items[i].default_expr) {
            required_count++;
        }
    }

    if (required_count_out) {
        *required_count_out = required_count;
    }

    return argument_count >= required_count && argument_count <= maximum_count;
}

static bool tc_callable_parameter_type_at(TypeChecker *checker,
                                          const AstParameterList *parameters,
                                          size_t argument_index,
                                          CheckedType *parameter_type_out) {
    size_t parameter_index;

    if (!checker || !parameter_type_out) {
        return false;
    }

    if (!parameters || parameters->count == 0) {
        return false;
    }

    parameter_index = argument_index < parameters->count
        ? argument_index
        : parameters->count - 1;
    if (parameters->items[parameter_index].is_untyped) {
        *parameter_type_out = tc_checked_type_external();
        return true;
    }
    *parameter_type_out = tc_checked_type_from_ast_type(
        checker,
        &parameters->items[parameter_index].type);
    return !checker->has_error;
}

static const Symbol *tc_select_overload_symbol(TypeChecker *checker,
                                               const AstExpression *callee_identifier,
                                               const OverloadSet *overload_set,
                                               const CheckedType *argument_types,
                                               size_t argument_count) {
    const Symbol *exact_match = NULL;
    const Symbol *widening_match = NULL;
    size_t exact_match_count = 0;
    size_t widening_match_count = 0;
    size_t arity_match_count = 0;
    size_t i;

    if (!checker || !callee_identifier || !overload_set) {
        return NULL;
    }

    for (i = 0; i < overload_set->symbol_count; i++) {
        const Symbol *candidate = overload_set->symbols[i];
        const TypeCheckInfo *candidate_info = tc_resolve_symbol_info(checker, candidate);
        bool exact_candidate = true;
        bool widening_candidate = true;
        size_t arg_index;

        if (!candidate_info) {
            return NULL;
        }
        if (!candidate_info->is_callable) {
            continue;
        }
        if (!tc_callable_parameters_accept_arity(candidate_info->parameters,
                                                 argument_count,
                                                 NULL)) {
            continue;
        }

        arity_match_count++;
        for (arg_index = 0; arg_index < argument_count; arg_index++) {
            CheckedType parameter_type;

            if (!candidate_info->parameters ||
                !tc_callable_parameter_type_at(checker,
                                              candidate_info->parameters,
                                              arg_index,
                                              &parameter_type)) {
                exact_candidate = false;
                widening_candidate = false;
                break;
            }

            if (!tc_checked_type_equals(parameter_type, argument_types[arg_index])) {
                exact_candidate = false;
            }
            if (!tc_checked_type_assignable(parameter_type, argument_types[arg_index])) {
                widening_candidate = false;
                break;
            }
        }
        if (checker->has_error) {
            return NULL;
        }

        if (exact_candidate) {
            exact_match = candidate;
            exact_match_count++;
            continue;
        }
        if (widening_candidate) {
            widening_match = candidate;
            widening_match_count++;
        }
    }

    if (exact_match_count == 1) {
        return exact_match;
    }
    if (exact_match_count > 1) {
        tc_set_error_at(checker,
                        callee_identifier->source_span,
                        &overload_set->declaration_span,
                        "Call to overload set '%s' is ambiguous.",
                        overload_set->name ? overload_set->name : "<anonymous>");
        return NULL;
    }
    if (widening_match_count == 1) {
        return widening_match;
    }
    if (widening_match_count > 1) {
        tc_set_error_at(checker,
                        callee_identifier->source_span,
                        &overload_set->declaration_span,
                        "Call to overload set '%s' is ambiguous.",
                        overload_set->name ? overload_set->name : "<anonymous>");
        return NULL;
    }

    if (arity_match_count == 0) {
        tc_set_error_at(checker,
                        callee_identifier->source_span,
                        &overload_set->declaration_span,
                        "No overload of '%s' accepts %zu argument%s.",
                        overload_set->name ? overload_set->name : "<anonymous>",
                        argument_count,
                        argument_count == 1 ? "" : "s");
    } else {
        tc_set_error_at(checker,
                        callee_identifier->source_span,
                        &overload_set->declaration_span,
                        "No overload of '%s' matches the provided argument types.",
                        overload_set->name ? overload_set->name : "<anonymous>");
    }
    return NULL;
}

static bool tc_try_resolve_overload_call(TypeChecker *checker,
                                         const AstExpression *expression) {
    const AstExpression *callee_identifier;
    const SymbolResolution *resolution;
    CheckedType *argument_types = NULL;
    size_t i;

    if (!checker || !expression || expression->kind != AST_EXPR_CALL) {
        return false;
    }

    callee_identifier = tc_strip_grouping_expression(expression->as.call.callee);
    if (!callee_identifier || callee_identifier->kind != AST_EXPR_IDENTIFIER) {
        return false;
    }

    resolution = symbol_table_find_resolution(checker->symbols, callee_identifier);
    if (!resolution || resolution->symbol || !resolution->overload_set) {
        return false;
    }

    if (expression->as.call.arguments.count > 0) {
        argument_types = calloc(expression->as.call.arguments.count, sizeof(*argument_types));
        if (!argument_types) {
            tc_set_error_at(checker,
                            expression->source_span,
                            NULL,
                            "Out of memory while resolving overload call.");
            return true;
        }
    }

    for (i = 0; i < expression->as.call.arguments.count; i++) {
        const TypeCheckInfo *argument_info =
            tc_check_expression(checker, expression->as.call.arguments.items[i]);

        if (!argument_info) {
            free(argument_types);
            return true;
        }
        if (tc_type_check_source_type(argument_info).kind == CHECKED_TYPE_VOID) {
            tc_set_error_at(checker,
                            expression->as.call.arguments.items[i]->source_span,
                            NULL,
                            "Call arguments cannot have type void.");
            free(argument_types);
            return true;
        }
        argument_types[i] = tc_type_check_source_type(argument_info);
    }

    {
        const Symbol *selected_symbol = tc_select_overload_symbol(checker,
                                                                  callee_identifier,
                                                                  resolution->overload_set,
                                                                  argument_types,
                                                                  expression->as.call.arguments.count);
        free(argument_types);
        if (!selected_symbol) {
            return true;
        }
        if (!symbol_table_select_resolution((SymbolTable *)checker->symbols,
                                            callee_identifier,
                                            selected_symbol)) {
            tc_set_error_at(checker,
                            callee_identifier->source_span,
                            NULL,
                            "Internal error: failed to record overload resolution.");
            return true;
        }
    }

    return true;
}

static bool tc_check_builtin_type_query_call(TypeChecker *checker,
                                             const AstExpression *expression,
                                             TypeCheckInfo *info) {
    const AstExpression *callee;
    const char *builtin_name;
    size_t expected_argument_count;
    size_t i;

    if (!checker || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee || !info) {
        return false;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        tc_identifier_has_symbol_or_overload_resolution(checker, callee) ||
        !callee->as.identifier) {
        return false;
    }

    builtin_name = callee->as.identifier;
    {
        const CalyndaBuiltinFunction *builtin = calynda_builtin_function(builtin_name);

        if (!builtin || builtin->kind != CALYNDA_BUILTIN_QUERY) {
            return false;
        }
        expected_argument_count = builtin->arity;
    }

    if (expression->as.call.arguments.count != expected_argument_count) {
        tc_set_error_at(checker,
                        expression->source_span,
                        NULL,
                        "%s expects exactly %zu argument%s but got %zu.",
                        builtin_name,
                        expected_argument_count,
                        expected_argument_count == 1 ? "" : "s",
                        expression->as.call.arguments.count);
        return true;
    }

    for (i = 0; i < expression->as.call.arguments.count; i++) {
        const TypeCheckInfo *argument_info = tc_check_expression(
            checker,
            expression->as.call.arguments.items[i]);

        if (!argument_info) {
            return true;
        }

        if (tc_type_check_source_type(argument_info).kind == CHECKED_TYPE_VOID) {
            tc_set_error_at(checker,
                            expression->as.call.arguments.items[i]->source_span,
                            NULL,
                            "%s cannot be applied to a void expression.",
                            builtin_name);
            return true;
        }
    }

    *info = tc_type_check_info_make(
        strcmp(builtin_name, "typeof") == 0
            ? tc_checked_type_value(AST_PRIMITIVE_STRING, 0)
            : tc_checked_type_value(AST_PRIMITIVE_BOOL, 0));
    return true;
}

static bool tc_check_builtin_fence_call(TypeChecker *checker,
                                        const AstExpression *expression,
                                        TypeCheckInfo *info) {
    const AstExpression *callee;

    if (!checker || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee || !info) {
        return false;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        tc_identifier_has_symbol_or_overload_resolution(checker, callee) ||
        !callee->as.identifier || strcmp(callee->as.identifier, "fence") != 0) {
        return false;
    }

    if (expression->as.call.arguments.count != 0) {
        tc_set_error_at(checker,
                        expression->source_span,
                        NULL,
                        "fence expects exactly 0 arguments but got %zu.",
                        expression->as.call.arguments.count);
        return true;
    }

    *info = tc_type_check_info_make(tc_checked_type_void());
    return true;
}

static bool tc_builtin_allows_cache_address_type(CheckedType type) {
    if (tc_checked_type_is_integral(type)) {
        return true;
    }

    return type.kind == CHECKED_TYPE_NAMED &&
           type.array_depth == 0 &&
           type.name != NULL &&
           (strcmp(type.name, "ptr") == 0 || strcmp(type.name, "mmio") == 0);
}

static bool tc_check_builtin_cache_call(TypeChecker *checker,
                                        const AstExpression *expression,
                                        TypeCheckInfo *info) {
    const AstExpression *callee;
    const char *builtin_name;

    if (!checker || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee || !info) {
        return false;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        tc_identifier_has_symbol_or_overload_resolution(checker, callee) ||
        !callee->as.identifier) {
        return false;
    }

    builtin_name = callee->as.identifier;
    if (strcmp(builtin_name, "cacheclean") == 0) {
        const TypeCheckInfo *argument_info;
        CheckedType argument_type;
        char argument_text[64];

        if (expression->as.call.arguments.count != 1) {
            tc_set_error_at(checker,
                            expression->source_span,
                            NULL,
                            "cacheclean expects exactly 1 argument but got %zu.",
                            expression->as.call.arguments.count);
            return true;
        }

        argument_info = tc_check_expression(checker,
                                            expression->as.call.arguments.items[0]);
        if (!argument_info) {
            return true;
        }

        argument_type = tc_type_check_source_type(argument_info);
        if (!tc_builtin_allows_cache_address_type(argument_type)) {
            checked_type_to_string(argument_type, argument_text, sizeof(argument_text));
            tc_set_error_at(checker,
                            expression->as.call.arguments.items[0]->source_span,
                            NULL,
                            "cacheclean expects an integral, ptr<T>, or mmio<T> address but got %s.",
                            argument_text);
            return true;
        }

        *info = tc_type_check_info_make(tc_checked_type_void());
        return true;
    }

    if (strcmp(builtin_name, "cachefinal") != 0) {
        return false;
    }

    if (expression->as.call.arguments.count != 0) {
        tc_set_error_at(checker,
                        expression->source_span,
                        NULL,
                        "cachefinal expects exactly 0 arguments but got %zu.",
                        expression->as.call.arguments.count);
        return true;
    }

    *info = tc_type_check_info_make(tc_checked_type_void());
    return true;
}

static bool tc_check_builtin_array_call(TypeChecker *checker,
                                        const AstExpression *expression,
                                        TypeCheckInfo *info) {
    const AstExpression *callee;
    const AstExpression *argument;
    const TypeCheckInfo *argument_info;
    CheckedType argument_type;
    const char *builtin_name;
    char argument_text[64];

    if (!checker || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee || !info) {
        return false;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        tc_identifier_has_symbol_or_overload_resolution(checker, callee) ||
        !callee->as.identifier) {
        return false;
    }

    if (strcmp(callee->as.identifier, "car") != 0 &&
        strcmp(callee->as.identifier, "cdr") != 0) {
        return false;
    }

    builtin_name = callee->as.identifier;
    if (expression->as.call.arguments.count != 1) {
        tc_set_error_at(checker,
                        expression->source_span,
                        NULL,
                        "%s expects exactly 1 argument but got %zu.",
                        builtin_name,
                        expression->as.call.arguments.count);
        return true;
    }

    argument = expression->as.call.arguments.items[0];
    argument_info = tc_check_expression(checker, argument);
    if (!argument_info) {
        return true;
    }

    argument_type = tc_type_check_source_type(argument_info);
    if (tc_checked_type_is_string(argument_type)) {
        *info = tc_type_check_info_make(
            strcmp(builtin_name, "car") == 0
                ? tc_checked_type_value(AST_PRIMITIVE_CHAR, 0)
                : argument_type);
        return true;
    }

    /* generic arr<T> / arr<?> — element type is unknown */
    if (argument_type.kind == CHECKED_TYPE_NAMED &&
        argument_type.name &&
        strcmp(argument_type.name, "arr") == 0) {
        *info = tc_type_check_info_make(
            strcmp(builtin_name, "car") == 0
                ? tc_checked_type_external()
                : argument_type);
        return true;
    }

    if (argument_type.kind != CHECKED_TYPE_VALUE || argument_type.array_depth == 0) {
        checked_type_to_string(argument_type, argument_text, sizeof(argument_text));
        tc_set_error_at(checker,
                        argument->source_span,
                        NULL,
                        "%s expects a homogeneous array (T[]) or string argument but got %s.",
                        builtin_name,
                        argument_text);
        return true;
    }

    *info = tc_type_check_info_make(
        strcmp(builtin_name, "car") == 0
            ? tc_checked_type_consume_array_prefix(argument_type, 1)
            : argument_type);
    return true;
}

static bool tc_check_builtin_concurrency_call(TypeChecker *checker,
                                              const AstExpression *expression,
                                              TypeCheckInfo *info) {
    const AstExpression *target;
    const char *member_name;

    if (!expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee ||
        expression->as.call.callee->kind != AST_EXPR_MEMBER ||
        !info) {
        return false;
    }

    target = expression->as.call.callee->as.member.target;
    member_name = expression->as.call.callee->as.member.member;
    if (!target || !member_name) {
        return false;
    }

    if (target->kind == AST_EXPR_IDENTIFIER &&
        target->as.identifier &&
        strcmp(target->as.identifier, "Atomic") == 0 &&
        strcmp(member_name, "new") == 0) {
        const TypeCheckInfo *argument_info;

        if (expression->as.call.arguments.count != 1) {
            tc_set_error_at(checker,
                            expression->source_span,
                            NULL,
                            "Atomic.new expects exactly 1 argument but got %zu.",
                            expression->as.call.arguments.count);
            return true;
        }

        argument_info = tc_check_expression(checker,
                                            expression->as.call.arguments.items[0]);
        if (!argument_info) {
            return true;
        }
        if (tc_type_check_source_type(argument_info).kind == CHECKED_TYPE_VOID) {
            tc_set_error_at(checker,
                            expression->as.call.arguments.items[0]->source_span,
                            NULL,
                            "Atomic.new cannot be initialized from a void expression.");
            return true;
        }

        *info = tc_type_check_info_make(tc_checked_type_named("Atomic", 1, 0));
        tc_type_check_info_set_first_generic_arg(info,
                                                 tc_type_check_source_type(argument_info));
        return true;
    }

    {
        const TypeCheckInfo *target_info = tc_check_expression(checker, target);
        CheckedType target_generic_arg;
        bool has_target_generic_arg;

        if (!target_info) {
            return true;
        }

        has_target_generic_arg = tc_type_check_info_first_generic_arg(checker,
                                                                      target_info,
                                                                      NULL,
                                                                      &target_generic_arg);
        if (checker->has_error) {
            return true;
        }

        if (!tc_checked_type_is_named_type(target_info->type, "Atomic")) {
            return false;
        }

        if (strcmp(member_name, "load") == 0) {
            if (expression->as.call.arguments.count != 0) {
                tc_set_error_at(checker,
                                expression->source_span,
                                NULL,
                                "Atomic.load expects 0 arguments but got %zu.",
                                expression->as.call.arguments.count);
                return true;
            }

            *info = tc_type_check_info_make(has_target_generic_arg
                                                ? target_generic_arg
                                                : tc_checked_type_external());
            return true;
        }

        if (strcmp(member_name, "store") == 0 ||
            strcmp(member_name, "exchange") == 0) {
            const TypeCheckInfo *argument_info;

            if (expression->as.call.arguments.count != 1) {
                tc_set_error_at(checker,
                                expression->source_span,
                                NULL,
                                "Atomic.%s expects exactly 1 argument but got %zu.",
                                member_name,
                                expression->as.call.arguments.count);
                return true;
            }

            argument_info = tc_check_expression(checker,
                                                expression->as.call.arguments.items[0]);
            if (!argument_info) {
                return true;
            }

            if (has_target_generic_arg &&
                !tc_checked_type_assignable(target_generic_arg,
                                            tc_type_check_source_type(argument_info))) {
                char expected_text[64];
                char actual_text[64];

                checked_type_to_string(target_generic_arg,
                                       expected_text,
                                       sizeof(expected_text));
                checked_type_to_string(tc_type_check_source_type(argument_info),
                                       actual_text,
                                       sizeof(actual_text));
                tc_set_error_at(checker,
                                expression->as.call.arguments.items[0]->source_span,
                                &target->source_span,
                                "Atomic.%s expects %s but got %s.",
                                member_name,
                                expected_text,
                                actual_text);
                return true;
            }

            *info = tc_type_check_info_make(
                strcmp(member_name, "store") == 0
                    ? tc_checked_type_void()
                    : (has_target_generic_arg
                           ? target_generic_arg
                           : tc_checked_type_external()));
            return true;
        }
    }

    return false;
}

const TypeCheckInfo *tc_check_expression_ext(TypeChecker *checker,
                                             const AstExpression *expression) {
    TypeCheckInfo info = tc_type_check_info_make(tc_checked_type_invalid());

    switch (expression->kind) {
    case AST_EXPR_TERNARY:
        {
            const TypeCheckInfo *condition_info = tc_check_expression(checker,
                                                                      expression->as.ternary.condition);
            const TypeCheckInfo *then_info;
            const TypeCheckInfo *else_info;
            CheckedType merged_type;
            char then_text[64];
            char else_text[64];

            if (!condition_info) {
                return NULL;
            }

            if (!tc_checked_type_is_bool(tc_type_check_source_type(condition_info))) {
                char condition_text[64];

                checked_type_to_string(tc_type_check_source_type(condition_info),
                                       condition_text,
                                       sizeof(condition_text));
                tc_set_error_at(checker,
                                expression->as.ternary.condition->source_span,
                                NULL,
                                "Ternary condition must have type bool but got %s.",
                                condition_text);
                return NULL;
            }

            then_info = tc_check_expression(checker, expression->as.ternary.then_branch);
            else_info = tc_check_expression(checker, expression->as.ternary.else_branch);
            if (!then_info || !else_info) {
                return NULL;
            }

            if (!tc_merge_types_for_inference(tc_type_check_source_type(then_info),
                                              tc_type_check_source_type(else_info),
                                              &merged_type)) {
                checked_type_to_string(tc_type_check_source_type(then_info),
                                       then_text,
                                       sizeof(then_text));
                checked_type_to_string(tc_type_check_source_type(else_info),
                                       else_text,
                                       sizeof(else_text));
                tc_set_error_at(checker,
                                expression->as.ternary.else_branch->source_span,
                                &expression->as.ternary.then_branch->source_span,
                                (tc_type_check_source_type(then_info).array_depth > 0 &&
                                 tc_type_check_source_type(else_info).array_depth > 0)
                                    ? "Ternary branches must have compatible declared array types, but got %s and %s."
                                    : "Ternary branches must have compatible types, but got %s and %s.",
                                then_text,
                                else_text);
                return NULL;
            }

            info = tc_type_check_info_make(merged_type);
        }
        break;

    case AST_EXPR_BINARY:
        {
            const TypeCheckInfo *left_info = tc_check_expression(checker, expression->as.binary.left);
            const TypeCheckInfo *right_info = tc_check_expression(checker, expression->as.binary.right);
            CheckedType result_type;

            if (!left_info || !right_info) {
                return NULL;
            }

            if (!tc_check_binary_operator(checker,
                                          expression,
                                          expression->as.binary.operator,
                                          tc_type_check_source_type(left_info),
                                          tc_type_check_source_type(right_info),
                                          &result_type)) {
                return NULL;
            }

            info = tc_type_check_info_make(result_type);
        }
        break;

    case AST_EXPR_UNARY:
        {
            const TypeCheckInfo *operand_info = tc_check_expression(checker,
                                                                     expression->as.unary.operand);
            CheckedType operand_type;
            char operand_text[64];

            if (!operand_info) {
                return NULL;
            }

            operand_type = tc_type_check_source_type(operand_info);
            switch (expression->as.unary.operator) {
            case AST_UNARY_OP_LOGICAL_NOT:
                if (!tc_checked_type_is_bool(operand_type)) {
                    checked_type_to_string(operand_type, operand_text, sizeof(operand_text));
                    tc_set_error_at(checker,
                                    expression->source_span,
                                    NULL,
                                    "Operator '!' requires bool but got %s.",
                                    operand_text);
                    return NULL;
                }
                info = tc_type_check_info_make(tc_checked_type_value(AST_PRIMITIVE_BOOL, 0));
                break;

            case AST_UNARY_OP_BITWISE_NOT:
                if (!tc_checked_type_is_integral(operand_type)) {
                    checked_type_to_string(operand_type, operand_text, sizeof(operand_text));
                    tc_set_error_at(checker,
                                    expression->source_span,
                                    NULL,
                                    "Operator '~' requires an integral operand but got %s.",
                                    operand_text);
                    return NULL;
                }
                info = tc_type_check_info_make(operand_type);
                break;

            case AST_UNARY_OP_NEGATE:
            case AST_UNARY_OP_PLUS:
            case AST_UNARY_OP_PRE_INCREMENT:
            case AST_UNARY_OP_PRE_DECREMENT:
            case AST_UNARY_OP_DEREF:
            case AST_UNARY_OP_ADDRESS_OF:
                if (!tc_checked_type_is_numeric(operand_type)) {
                    checked_type_to_string(operand_type, operand_text, sizeof(operand_text));
                    tc_set_error_at(checker,
                                    expression->source_span,
                                    NULL,
                                    "Unary operator requires a numeric operand but got %s.",
                                    operand_text);
                    return NULL;
                }
                info = tc_type_check_info_make(operand_type);
                break;
            }
        }
        break;

    case AST_EXPR_CALL:
        {
            const AstExpression *stdlib_callee = expression->as.call.callee;
            const char *stdlib_name = tc_stdlib_builtin_name(checker, stdlib_callee);

            while (stdlib_callee && stdlib_callee->kind == AST_EXPR_GROUPING) {
                stdlib_callee = stdlib_callee->as.grouping.inner;
            }
            if (stdlib_name) {
                if (expression->as.call.arguments.count > 1) {
                    tc_set_error_at(checker,
                                    expression->source_span,
                                    NULL,
                                    "io.stdlib.%s takes at most one argument, but got %zu. Combine values with a template literal, as in %s(`${a} ${b}`).",
                                    stdlib_name,
                                    expression->as.call.arguments.count,
                                    stdlib_name);
                    return NULL;
                }
                checker->direct_stdlib_callee = stdlib_callee;
            }

            if (tc_check_builtin_type_query_call(checker, expression, &info)) {
                if (checker->has_error) {
                    return NULL;
                }
                break;
            }

            if (tc_check_builtin_array_call(checker, expression, &info)) {
                if (checker->has_error) {
                    return NULL;
                }
                break;
            }

            if (tc_check_builtin_fence_call(checker, expression, &info)) {
                if (checker->has_error) {
                    return NULL;
                }
                break;
            }

            if (tc_check_builtin_cache_call(checker, expression, &info)) {
                if (checker->has_error) {
                    return NULL;
                }
                break;
            }

            if (tc_check_builtin_concurrency_call(checker, expression, &info)) {
                if (checker->has_error) {
                    return NULL;
                }
                break;
            }

            if (tc_try_resolve_overload_call(checker, expression)) {
                if (checker->has_error) {
                    return NULL;
                }
            }

            if (stdlib_name) {
                checker->direct_stdlib_callee = stdlib_callee;
            }
            const TypeCheckInfo *callee_info = tc_check_expression(checker,
                                                                      expression->as.call.callee);
            size_t i;

            if (!callee_info) {
                return NULL;
            }

            if (!callee_info->is_callable) {
                /* Allow calling an untyped (var) parameter: its type is EXTERNAL and we
                   treat it as a dynamic callable that returns EXTERNAL. */
                if (callee_info->type.kind == CHECKED_TYPE_EXTERNAL) {
                    for (i = 0; i < expression->as.call.arguments.count; i++) {
                        if (!tc_check_expression(checker,
                                                 expression->as.call.arguments.items[i])) {
                            return NULL;
                        }
                    }
                    tc_maybe_emit_external_call_performance_warning(checker, expression);
                    info = tc_type_check_info_make_external_value();
                    return tc_store_expression_info(checker, expression, info);
                }

                {
                    char callee_text[64];

                    checked_type_to_string(callee_info->type, callee_text, sizeof(callee_text));
                    tc_set_error_at(checker,
                                    expression->as.call.callee->source_span,
                                    NULL,
                                    "Expression of type %s is not callable.",
                                    callee_text);
                    return NULL;
                }
            }

            if (callee_info->parameters) {
                bool has_varargs = callee_info->parameters->count > 0 &&
                    callee_info->parameters->items[callee_info->parameters->count - 1].is_varargs;
                size_t required_count = 0;
                size_t maximum_count = has_varargs
                    ? (size_t)-1
                    : callee_info->parameters->count;

                /* Default arguments are filled in only when the call names
                 * the function it calls. */
                bool defaults_apply = tc_callee_names_function_declaration(
                    checker, expression->as.call.callee);
                bool has_defaults = false;

                for (i = 0; i < callee_info->parameters->count; i++) {
                    if (callee_info->parameters->items[i].is_varargs) {
                        break;
                    }
                    if (callee_info->parameters->items[i].default_expr) {
                        has_defaults = true;
                    }
                    if (!defaults_apply || !callee_info->parameters->items[i].default_expr) {
                        required_count++;
                    }
                }

                if (expression->as.call.arguments.count < required_count ||
                    expression->as.call.arguments.count > maximum_count) {
                    if (has_varargs) {
                        tc_set_error_at(checker,
                                        expression->source_span,
                                        NULL,
                                        "Call expects at least %zu argument%s but got %zu.",
                                        required_count,
                                        required_count == 1 ? "" : "s",
                                        expression->as.call.arguments.count);
                    } else if (required_count == maximum_count) {
                        tc_set_error_at(checker,
                                        expression->source_span,
                                        NULL,
                                        "Call expects %zu argument%s but got %zu.%s",
                                        required_count,
                                        required_count == 1 ? "" : "s",
                                        expression->as.call.arguments.count,
                                        has_defaults && !defaults_apply
                                            ? " Default arguments are filled in only when a function is called by the name it was declared with; a variable can hold any function of its type."
                                            : "");
                    } else {
                        tc_set_error_at(checker,
                                        expression->source_span,
                                        NULL,
                                        "Call expects between %zu and %zu argument%s but got %zu.",
                                        required_count,
                                        maximum_count,
                                        maximum_count == 1 ? "" : "s",
                                        expression->as.call.arguments.count);
                    }
                    return NULL;
                }
            }

            for (i = 0; i < expression->as.call.arguments.count; i++) {
                const AstExpression *arg_expr = expression->as.call.arguments.items[i];
                const TypeCheckInfo *argument_info;

                /* For |var (block) parameters: if the argument is an explicit lambda,
                   type-check its return statements against the outer function's return
                   type so that `return expr` inside the block is validated correctly. */
                if (callee_info->parameters) {
                    size_t param_index = (i < callee_info->parameters->count)
                        ? i
                        : callee_info->parameters->count - 1;

                    if (callee_info->parameters->items[param_index].is_block &&
                        arg_expr->kind == AST_EXPR_LAMBDA &&
                        checker->has_outer_return_type) {
                        argument_info = tc_check_lambda_expression(
                            checker, arg_expr,
                            &checker->outer_return_type,
                            checker->outer_return_ast_type,
                            &callee_info->parameters->items[param_index].name_span,
                            true);
                        if (!argument_info) {
                            return NULL;
                        }
                        continue;
                    }
                    if (!callee_info->parameters->items[param_index].is_untyped &&
                        !tc_check_lambda_for_function_type(
                            checker, arg_expr,
                            tc_checked_type_from_ast_type(
                                checker, &callee_info->parameters->items[param_index].type))) {
                        return NULL;
                    }
                }

                argument_info = tc_check_expression(checker, arg_expr);

                if (!argument_info) {
                    return NULL;
                }

                if (callee_info->parameters) {
                    size_t param_index = (i < callee_info->parameters->count)
                        ? i
                        : callee_info->parameters->count - 1;

                    if (checker->has_error) {
                        return NULL;
                    }

                    /* Untyped (var) parameters accept any argument — skip type check. */
                    if (callee_info->parameters->items[param_index].is_untyped) {
                        continue;
                    }

                    {
                    CheckedType parameter_type = tc_checked_type_from_ast_type(checker,
                            &callee_info->parameters->items[param_index].type);
                    CheckedType argument_type = tc_type_check_source_type(argument_info);

                    if (checker->has_error) {
                        return NULL;
                    }

                    if (!tc_validate_sized_array_argument(
                            checker,
                            &callee_info->parameters->items[param_index].type,
                            0,
                            arg_expr,
                            &callee_info->parameters->items[param_index].name_span,
                            callee_info->parameters->items[param_index].name)) {
                        return NULL;
                    }

                    if (!tc_checked_type_assignable(parameter_type, argument_type)) {
                        char expected_text[64];
                        char actual_text[64];

                        checked_type_to_string(parameter_type,
                                               expected_text,
                                               sizeof(expected_text));
                        checked_type_to_string(argument_type,
                                               actual_text,
                                               sizeof(actual_text));
                        tc_set_error_at(checker,
                                        expression->as.call.arguments.items[i]->source_span,
                                        &callee_info->parameters->items[param_index].name_span,
                                        "Argument %zu to call expects %s but got %s.",
                                        i + 1,
                                        expected_text,
                                        actual_text);
                        return NULL;
                    }
                    if (!tc_check_integer_conversion(checker,
                                                     parameter_type,
                                                     argument_type,
                                                     expression->as.call.arguments.items[i])) {
                        return NULL;
                    }
                    } /* end typed-parameter block */
                } else if (tc_type_check_source_type(argument_info).kind == CHECKED_TYPE_VOID) {
                    tc_set_error_at(checker,
                                    expression->as.call.arguments.items[i]->source_span,
                                    NULL,
                                    "Call arguments cannot have type void.");
                    return NULL;
                }
            }

            info = tc_type_check_info_make(callee_info->callable_return_type);
            if (callee_info->callable_return_array_shape_type &&
                callee_info->callable_return_array_shape_consumed_dimensions <
                    callee_info->callable_return_array_shape_type->dimension_count) {
                info.array_shape_type = callee_info->callable_return_array_shape_type;
                info.array_shape_consumed_dimensions =
                    callee_info->callable_return_array_shape_consumed_dimensions;
            }
        }
        break;

    default:
        return tc_check_expression_more(checker, expression);
    }

    return tc_store_expression_info(checker, expression, info);
}
