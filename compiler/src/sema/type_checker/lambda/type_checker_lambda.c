#include "type_checker_internal.h"

static bool tc_find_parameter_index(const AstParameterList *parameters,
                                    const Symbol *symbol,
                                    size_t *out_index) {
    size_t i;

    if (!parameters || !symbol || !out_index) {
        return false;
    }

    for (i = 0; i < parameters->count; i++) {
        if (strcmp(parameters->items[i].name, symbol->name) == 0) {
            *out_index = i;
            return true;
        }
    }

    return false;
}

static bool tc_validate_default_parameter_references(TypeChecker *checker,
                                                     const AstExpression *expression,
                                                     const AstParameterList *parameters,
                                                     size_t parameter_index,
                                                     const AstParameter *parameter) {
    size_t i;

    if (!expression) {
        return true;
    }

    switch (expression->kind) {
    case AST_EXPR_IDENTIFIER:
        {
            const Symbol *symbol = symbol_table_resolve_identifier(checker->symbols, expression);
            size_t referenced_index;

            if (symbol &&
                symbol->kind == SYMBOL_KIND_PARAMETER &&
                tc_find_parameter_index(parameters, symbol, &referenced_index) &&
                referenced_index >= parameter_index) {
                tc_set_error_at(checker,
                                expression->source_span,
                                &parameter->name_span,
                                "Default value for parameter '%s' can only reference earlier parameters.",
                                parameter->name);
                return false;
            }
        }
        return true;

    case AST_EXPR_LAMBDA:
        return true;

    case AST_EXPR_ASSIGNMENT:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.assignment.target,
                                                        parameters,
                                                        parameter_index,
                                                        parameter) &&
               tc_validate_default_parameter_references(checker,
                                                        expression->as.assignment.value,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_TERNARY:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.ternary.condition,
                                                        parameters,
                                                        parameter_index,
                                                        parameter) &&
               tc_validate_default_parameter_references(checker,
                                                        expression->as.ternary.then_branch,
                                                        parameters,
                                                        parameter_index,
                                                        parameter) &&
               tc_validate_default_parameter_references(checker,
                                                        expression->as.ternary.else_branch,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_BINARY:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.binary.left,
                                                        parameters,
                                                        parameter_index,
                                                        parameter) &&
               tc_validate_default_parameter_references(checker,
                                                        expression->as.binary.right,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_UNARY:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.unary.operand,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_CALL:
        if (!tc_validate_default_parameter_references(checker,
                                                      expression->as.call.callee,
                                                      parameters,
                                                      parameter_index,
                                                      parameter)) {
            return false;
        }
        for (i = 0; i < expression->as.call.arguments.count; i++) {
            if (!tc_validate_default_parameter_references(checker,
                                                          expression->as.call.arguments.items[i],
                                                          parameters,
                                                          parameter_index,
                                                          parameter)) {
                return false;
            }
        }
        return true;

    case AST_EXPR_INDEX:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.index.target,
                                                        parameters,
                                                        parameter_index,
                                                        parameter) &&
               tc_validate_default_parameter_references(checker,
                                                        expression->as.index.index,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_MEMBER:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.member.target,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_CAST:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.cast.expression,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_ARRAY_LITERAL:
        for (i = 0; i < expression->as.array_literal.elements.count; i++) {
            if (!tc_validate_default_parameter_references(checker,
                                                          expression->as.array_literal.elements.items[i],
                                                          parameters,
                                                          parameter_index,
                                                          parameter)) {
                return false;
            }
        }
        return true;

    case AST_EXPR_LITERAL:
        if (expression->as.literal.kind == AST_LITERAL_TEMPLATE) {
            for (i = 0; i < expression->as.literal.as.template_parts.count; i++) {
                const AstTemplatePart *part =
                    &expression->as.literal.as.template_parts.items[i];

                if (part->kind == AST_TEMPLATE_PART_EXPRESSION &&
                    !tc_validate_default_parameter_references(checker,
                                                              part->as.expression,
                                                              parameters,
                                                              parameter_index,
                                                              parameter)) {
                    return false;
                }
            }
        }
        return true;

    case AST_EXPR_GROUPING:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.grouping.inner,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_POST_INCREMENT:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.post_increment.operand,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_POST_DECREMENT:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.post_decrement.operand,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_DISCARD:
        return true;

    case AST_EXPR_NONLOCAL_RETURN:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.nonlocal_return_value,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);

    case AST_EXPR_MEMORY_OP:
        for (i = 0; i < expression->as.memory_op.arguments.count; i++) {
            if (!tc_validate_default_parameter_references(checker,
                                                          expression->as.memory_op.arguments.items[i],
                                                          parameters,
                                                          parameter_index,
                                                          parameter)) {
                return false;
            }
        }
        return true;

    case AST_EXPR_SPAWN:
        return tc_validate_default_parameter_references(checker,
                                                        expression->as.spawn.callable,
                                                        parameters,
                                                        parameter_index,
                                                        parameter);
    }

    return true;
}

bool tc_check_parameter_defaults(TypeChecker *checker,
                                 const AstParameterList *parameters) {
    size_t i;
    bool saw_default = false;

    if (!checker || !parameters) {
        return false;
    }

    for (i = 0; i < parameters->count; i++) {
        const AstParameter *parameter = &parameters->items[i];
        CheckedType parameter_type;

        if (parameter->default_expr == NULL) {
            /* A variadic parameter is never required: it may receive nothing. */
            if (saw_default && !parameter->is_varargs) {
                tc_set_error_at(checker,
                                parameter->name_span,
                                &parameters->items[i - 1].name_span,
                                "Required parameter '%s' cannot follow a parameter with a default value.",
                                parameter->name);
                return false;
            }
            continue;
        }

        if (parameter->is_varargs) {
            tc_set_error_at(checker,
                            parameter->name_span,
                            NULL,
                            "Varargs parameter '%s' cannot have a default value.",
                            parameter->name);
            return false;
        }

        {
            const TypeCheckInfo *default_info = tc_check_expression(checker,
                                                                    parameter->default_expr);
            CheckedType default_type;
            CheckedType merged_parameter_type;

            if (!default_info) {
                return false;
            }

            parameter_type = parameter->is_untyped
                ? tc_checked_type_external()
                : tc_checked_type_from_ast_type(checker, &parameter->type);
            default_type = tc_type_check_source_type(default_info);
            if (checker->has_error) {
                return false;
            }

            if (!parameter->is_untyped &&
                !tc_validate_sized_array_default_value(checker,
                                                       &parameter->type,
                                                       0,
                                                       parameter->default_expr,
                                                       &parameter->name_span,
                                                       parameter->name)) {
                return false;
            }

            if (!parameter->is_untyped &&
                !tc_checked_type_assignable(parameter_type, default_type)) {
                char expected_text[64];
                char actual_text[64];

                checked_type_to_string(parameter_type, expected_text, sizeof(expected_text));
                checked_type_to_string(default_type, actual_text, sizeof(actual_text));
                tc_set_error_at(checker,
                                parameter->default_expr->source_span,
                                &parameter->name_span,
                                "Default value for parameter '%s' expects %s but got %s.",
                                parameter->name,
                                expected_text,
                                actual_text);
                return false;
            }

            merged_parameter_type = parameter_type;
            if (!parameter->is_untyped &&
                !tc_checked_type_fill_missing_array_extents(checker,
                                                            parameter_type,
                                                            default_type,
                                                            &merged_parameter_type)) {
                return false;
            }

            if (!parameter->is_untyped &&
                tc_checked_type_has_runtime_omitted_array_extent(&parameter->type,
                                                                 merged_parameter_type)) {
                tc_set_performance_advisory_at(
                    checker,
                    parameter->default_expr->source_span,
                    &parameter->name_span,
                    "Default value for parameter '%s' omits an array length that cannot be inferred statically; length will be determined at runtime. Prefer an explicit extent or a statically sized default value when size-focused optimizations matter.",
                    parameter->name);
            }
        }

        if (!tc_validate_default_parameter_references(checker,
                                                      parameter->default_expr,
                                                      parameters,
                                                      i,
                                                      parameter)) {
            return false;
        }

        saw_default = true;
    }

    return true;
}

bool tc_resolve_parameters_in_scope(TypeChecker *checker,
                                    const AstParameterList *parameters,
                                    const Scope *scope) {
    size_t i;

    if (!parameters || !scope) {
        return false;
    }

    for (i = 0; i < parameters->count; i++) {
        const Symbol *symbol = scope_lookup_local(scope, parameters->items[i].name);

        if (!symbol) {
            tc_set_error_at(checker,
                            parameters->items[i].name_span,
                            NULL,
                            "Internal error: missing parameter symbol '%s'.",
                            parameters->items[i].name);
            return false;
        }

        if (!tc_resolve_symbol_info(checker, symbol)) {
            return false;
        }
    }

    return true;
}

static bool tc_lambda_parameters_match(TypeChecker *checker,
                                       const AstParameterList *parameters,
                                       const CheckedFunctionSignature *signature) {
    size_t i;

    if (parameters->count != signature->parameter_count) {
        return false;
    }
    for (i = 0; i < parameters->count; i++) {
        CheckedType written = parameters->items[i].is_untyped
            ? tc_checked_type_external()
            : tc_checked_type_from_ast_type(checker, &parameters->items[i].type);

        if (!tc_checked_type_equals(written, signature->parameter_types[i]) ||
            (parameters->items[i].is_varargs &&
             !(signature->has_varargs && i + 1 == parameters->count))) {
            return false;
        }
    }
    return true;
}

/*
 * `(int32) -> int32 inc = (int32 x) -> x + 1;` gives the binding the type of
 * the function, where the language wants the type the lambda returns:
 * `int32 inc = (int32 x) -> x + 1;`. When a lambda's result does not fit
 * the declared type for exactly that reason, say so. Returns true when it
 * reported.
 */
bool tc_report_lambda_declared_with_own_type(TypeChecker *checker,
                                             const AstExpression *lambda,
                                             CheckedType declared_type,
                                             CheckedType produced_type,
                                             AstSourceSpan span,
                                             const AstSourceSpan *related_span) {
    char declared_text[128];
    char return_text[128];

    if (!lambda || lambda->kind != AST_EXPR_LAMBDA ||
        !tc_checked_type_is_function(declared_type)) {
        return false;
    }
    if (!tc_checked_type_assignable(declared_type.function->return_type, produced_type) ||
        !tc_lambda_parameters_match(checker, &lambda->as.lambda.parameters,
                                    declared_type.function)) {
        return false;
    }
    checked_type_to_string(declared_type, declared_text, sizeof(declared_text));
    checked_type_to_string(declared_type.function->return_type, return_text, sizeof(return_text));
    tc_set_error_at(checker, span, related_span,
                    "%s is the type of this whole function. A binding given a lambda is declared with the type the lambda returns: write %s in place of %s.",
                    declared_text, return_text, declared_text);
    return true;
}

/*
 * A lambda written where a function of a known type is wanted (an argument,
 * the value assigned to a function variable, the function a function
 * returns) is checked against that type's return type, as a lambda binding
 * is against its declared type. So `(int32 v) -> stdlib.print(v)` is an
 * (int32) -> void where one is expected, and `(int32 x) -> x` an
 * (int32) -> int64. A lambda with other parameters is left alone and is
 * reported as the mismatch it is. Returns false after reporting an error.
 */
bool tc_check_lambda_for_function_type(TypeChecker *checker,
                                       const AstExpression *expression,
                                       CheckedType expected_type) {
    while (expression && expression->kind == AST_EXPR_GROUPING) {
        expression = expression->as.grouping.inner;
    }
    if (!expression || expression->kind != AST_EXPR_LAMBDA ||
        !tc_checked_type_is_function(expected_type) ||
        type_checker_get_expression_info(checker, expression) ||
        !tc_lambda_parameters_match(checker, &expression->as.lambda.parameters,
                                    expected_type.function)) {
        return !checker->has_error;
    }
    return tc_check_lambda_expression(checker, expression,
                                      &expected_type.function->return_type,
                                      NULL, NULL, false) != NULL;
}

const TypeCheckInfo *tc_check_lambda_expression(TypeChecker *checker,
                                                const AstExpression *expression,
                                                const CheckedType *expected_return_type,
                                                const AstType *expected_return_ast_type,
                                                const AstSourceSpan *related_span,
                                                bool is_nlr_block) {
    const Scope *lambda_scope;
    CheckedType return_type;
    AstSourceSpan return_span;
    const AstType *inferred_return_shape_type = NULL;
    size_t inferred_return_shape_consumed_dimensions = 0;
    TypeCheckInfo info;

    if (!checker || !expression || expression->kind != AST_EXPR_LAMBDA) {
        return NULL;
    }

    if (!expected_return_type) {
        const TypeCheckInfo *cached_info = type_checker_get_expression_info(checker, expression);

        if (cached_info) {
            return cached_info;
        }
    }

    lambda_scope = symbol_table_find_scope(checker->symbols, expression, SCOPE_KIND_LAMBDA);
    if (!lambda_scope) {
        tc_set_error_at(checker,
                        expression->source_span,
                        NULL,
                        "Internal error: missing lambda scope.");
        return NULL;
    }

    if (!tc_resolve_parameters_in_scope(checker,
                                        &expression->as.lambda.parameters,
                                        lambda_scope)) {
        return NULL;
    }
    if (!tc_check_parameter_defaults(checker, &expression->as.lambda.parameters)) {
        return NULL;
    }

    memset(&return_span, 0, sizeof(return_span));
    if (expression->as.lambda.body.kind == AST_LAMBDA_BODY_BLOCK) {
        BlockContext context;
        CheckedType saved_outer_return_type = checker->outer_return_type;
        bool saved_has_outer = checker->has_outer_return_type;
        const AstType *saved_outer_return_ast_type = checker->outer_return_ast_type;
        bool ok;

        memset(&context, 0, sizeof(context));
        context.kind = BLOCK_CONTEXT_LAMBDA;
        context.has_expected_return_type = (expected_return_type != NULL);
        context.enforce_expected_return_type = (expected_return_type != NULL) && !is_nlr_block;
        if (expected_return_type) {
            context.expected_return_type = *expected_return_type;
        }
        context.expected_return_ast_type = expected_return_ast_type;
        context.owner_span = expression->source_span;
        context.lambda = expression;
        if (related_span && tc_source_span_is_valid(*related_span)) {
            context.related_span = *related_span;
            context.has_related_span = true;
        }

        /* Update outer_return_type so that |var argument type-checks can
           validate `return expr` arguments against this lambda's return type. */
        if (expected_return_type) {
            checker->outer_return_type = *expected_return_type;
            checker->has_outer_return_type = true;
            checker->outer_return_ast_type = expected_return_ast_type;
        }

        ok = tc_check_block(checker,
                            expression->as.lambda.body.as.block,
                            &context,
                            &return_type,
                            &return_span,
                            &inferred_return_shape_type,
                            &inferred_return_shape_consumed_dimensions);

        checker->outer_return_type = saved_outer_return_type;
        checker->has_outer_return_type = saved_has_outer;
        checker->outer_return_ast_type = saved_outer_return_ast_type;

        if (!ok) {
            return NULL;
        }

        if (expected_return_type) {
            CheckedType merged_return_type = *expected_return_type;

            if (!tc_checked_type_fill_missing_array_extents(checker,
                                                            *expected_return_type,
                                                            return_type,
                                                            &merged_return_type)) {
                return NULL;
            }

            return_type = merged_return_type;
        }
    } else {
        const TypeCheckInfo *body_info;

        if (expected_return_type &&
            !tc_check_lambda_for_function_type(checker,
                                               expression->as.lambda.body.as.expression,
                                               *expected_return_type)) {
            return NULL;
        }
        body_info = tc_check_expression(checker,
                                        expression->as.lambda.body.as.expression);

        if (!body_info) {
            return NULL;
        }

        return_type = tc_type_check_source_type(body_info);
        return_span = expression->as.lambda.body.as.expression->source_span;

        if (expected_return_ast_type &&
            !tc_validate_sized_array_return_value(checker,
                                                  expected_return_ast_type,
                                                  0,
                                                  expression->as.lambda.body.as.expression,
                                                  related_span,
                                                  "lambda body")) {
            return NULL;
        }

        if (expected_return_type &&
            !tc_checked_type_assignable(*expected_return_type, return_type)) {
            char expected_text[64];
            char actual_text[64];

            if (tc_report_lambda_declared_with_own_type(checker, expression,
                                                        *expected_return_type, return_type,
                                                        return_span, related_span)) {
                return NULL;
            }
            checked_type_to_string(*expected_return_type,
                                   expected_text,
                                   sizeof(expected_text));
            checked_type_to_string(return_type, actual_text, sizeof(actual_text));
            tc_set_error_at(checker,
                            return_span,
                            related_span,
                            "Lambda body must produce %s but got %s.",
                            expected_text,
                            actual_text);
            return NULL;
        }
        if (expected_return_type &&
            !body_info->is_callable &&
            !tc_check_integer_conversion(checker,
                                         *expected_return_type,
                                         return_type,
                                         expression->as.lambda.body.as.expression)) {
            return NULL;
        }

        if (expected_return_type) {
            CheckedType merged_return_type = *expected_return_type;

            if (!tc_checked_type_fill_missing_array_extents(checker,
                                                            *expected_return_type,
                                                            return_type,
                                                            &merged_return_type)) {
                return NULL;
            }

            return_type = merged_return_type;

            if (expected_return_ast_type &&
                tc_checked_type_has_runtime_omitted_array_extent(expected_return_ast_type,
                                                                 merged_return_type)) {
                tc_set_performance_advisory_at(
                    checker,
                    return_span,
                    related_span,
                    "Return type for lambda body omits an array length that cannot be inferred statically; length will be determined at runtime. Prefer an explicit extent or a statically sized return value when size-focused optimizations matter.");
            }
        }

        info = tc_type_check_info_make_callable(checker, return_type, &expression->as.lambda.parameters);
        if (expected_return_ast_type && expected_return_ast_type->dimension_count > 0) {
            info.callable_return_array_shape_type = expected_return_ast_type;
            info.callable_return_array_shape_consumed_dimensions = 0;
        } else if (body_info->array_shape_type) {
            info.callable_return_array_shape_type = body_info->array_shape_type;
            info.callable_return_array_shape_consumed_dimensions =
                body_info->array_shape_consumed_dimensions;
        }
        return tc_store_expression_info(checker, expression, info);
    }

    info = tc_type_check_info_make_callable(checker, return_type, &expression->as.lambda.parameters);
    if (expected_return_ast_type && expected_return_ast_type->dimension_count > 0) {
        info.callable_return_array_shape_type = expected_return_ast_type;
        info.callable_return_array_shape_consumed_dimensions = 0;
    } else if (inferred_return_shape_type) {
        info.callable_return_array_shape_type = inferred_return_shape_type;
        info.callable_return_array_shape_consumed_dimensions =
            inferred_return_shape_consumed_dimensions;
    }
    return tc_store_expression_info(checker, expression, info);
}

bool tc_check_start_decl(TypeChecker *checker, const AstStartDecl *start_decl) {
    const Scope *start_scope;
    CheckedType body_type;
    AstSourceSpan body_span;
    CheckedType int32_type = tc_checked_type_value(AST_PRIMITIVE_INT32, 0);
    char body_text[64];
    const char *entry_name = start_decl->is_boot ? "boot" : "start";

    start_scope = symbol_table_find_scope(checker->symbols, start_decl, SCOPE_KIND_START);
    if (!start_scope) {
        tc_set_error_at(checker, start_decl->start_span, NULL,
                        "Internal error: missing %s scope.", entry_name);
        return false;
    }

    if (!tc_resolve_parameters_in_scope(checker, &start_decl->parameters, start_scope)) {
        return false;
    }
    if (!tc_check_parameter_defaults(checker, &start_decl->parameters)) {
        return false;
    }

    if (start_decl->is_boot) {
        if (start_decl->parameters.count != 0) {
            tc_set_error_at(checker,
                            start_decl->start_span,
                            NULL,
                            "boot must declare zero parameters.");
            return false;
        }
    } else {
        if (start_decl->parameters.count > 1) {
            tc_set_error_at(checker,
                            start_decl->start_span,
                            NULL,
                            "start must declare zero parameters or one parameter of type string[].");
            return false;
        }

        if (start_decl->parameters.count == 1 &&
            (start_decl->parameters.items[0].type.kind != AST_TYPE_PRIMITIVE ||
             start_decl->parameters.items[0].type.primitive != AST_PRIMITIVE_STRING ||
             start_decl->parameters.items[0].type.dimension_count != 1 ||
             start_decl->parameters.items[0].type.dimensions[0].has_size)) {
            tc_set_error_at(checker,
                            start_decl->parameters.items[0].name_span,
                            &start_decl->start_span,
                            "start parameter must have type string[].");
            return false;
        }
    }

    body_span = start_decl->start_span;
    {
        bool saved_boot_context = checker->current_boot_context;

        checker->current_boot_context = start_decl->is_boot;
        if (start_decl->body.kind == AST_LAMBDA_BODY_BLOCK) {
            BlockContext context;

            memset(&context, 0, sizeof(context));
            context.kind = BLOCK_CONTEXT_START;
            context.owner_span = start_decl->start_span;
            context.related_span = start_decl->start_span;
            context.has_related_span = true;

            if (!tc_check_block(checker,
                                start_decl->body.as.block,
                                &context,
                                &body_type,
                                &body_span,
                                NULL,
                                NULL)) {
                checker->current_boot_context = saved_boot_context;
                return false;
            }
        } else {
            const TypeCheckInfo *body_info = tc_check_expression(checker,
                                                                 start_decl->body.as.expression);

            if (!body_info) {
                checker->current_boot_context = saved_boot_context;
                return false;
            }

            body_type = tc_type_check_source_type(body_info);
            body_span = start_decl->body.as.expression->source_span;
        }
        checker->current_boot_context = saved_boot_context;
    }

    if (body_type.kind == CHECKED_TYPE_VOID) {
        return true;
    }

    if (!tc_checked_type_assignable(int32_type, body_type)) {
        checked_type_to_string(body_type, body_text, sizeof(body_text));
        tc_set_error_at(checker,
                        body_span,
                        &start_decl->start_span,
                        "%s body must produce int32 or void but got %s.",
                        entry_name,
                        body_text);
        return false;
    }

    return true;
}

/* ---- Function declarations and variables that hold a function ----------- */

/*
 * A binding whose initializer is a lambda declares a function: the lambda,
 * or NULL when the symbol is a variable (which may still hold a function).
 */
const AstExpression *tc_symbol_lambda_declaration(const Symbol *symbol) {
    const AstExpression *initializer = NULL;

    if (!symbol || !symbol->declaration) {
        return NULL;
    }
    if (symbol->kind == SYMBOL_KIND_TOP_LEVEL_BINDING) {
        initializer = ((const AstBindingDecl *)symbol->declaration)->initializer;
    } else if (symbol->kind == SYMBOL_KIND_LOCAL) {
        initializer = ((const AstLocalBindingStatement *)symbol->declaration)->initializer;
    }
    while (initializer && initializer->kind == AST_EXPR_GROUPING) {
        initializer = initializer->as.grouping.inner;
    }
    return initializer && initializer->kind == AST_EXPR_LAMBDA ? initializer : NULL;
}

/*
 * True when a call names the function it calls, so which function runs is
 * known where the call is written. Only then can default arguments be
 * filled in: a variable, a parameter, an array element or a call result
 * can hold any function of its type, each with its own defaults or none.
 */
bool tc_callee_names_function_declaration(const TypeChecker *checker,
                                          const AstExpression *callee) {
    const Symbol *symbol;

    while (callee && callee->kind == AST_EXPR_GROUPING) {
        callee = callee->as.grouping.inner;
    }
    if (!checker || !callee) {
        return false;
    }
    if (callee->kind == AST_EXPR_LAMBDA || callee->kind == AST_EXPR_MEMBER) {
        return true;
    }
    if (callee->kind != AST_EXPR_IDENTIFIER) {
        return false;
    }
    symbol = symbol_table_resolve_identifier(checker->symbols, callee);
    if (!symbol) {
        return true; /* an overload set or a builtin, chosen by name */
    }
    if (symbol->kind == SYMBOL_KIND_PARAMETER) {
        return false;
    }
    if (symbol->kind == SYMBOL_KIND_TOP_LEVEL_BINDING || symbol->kind == SYMBOL_KIND_LOCAL) {
        return tc_symbol_lambda_declaration(symbol) != NULL;
    }
    return true;
}

/*
 * `target` is about to be given another value (`action` is "assign to" or
 * "swap"). A top-level function is code, not a variable, and calls to it
 * are bound to that code. A local function with default arguments has the
 * same problem in a smaller form: its calls fill in those defaults.
 */
bool tc_check_function_declaration_not_replaced(TypeChecker *checker,
                                                const AstExpression *target,
                                                const Symbol *target_symbol,
                                                const char *action) {
    const AstExpression *lambda;
    const char *name;
    size_t i;

    while (target && target->kind == AST_EXPR_GROUPING) {
        target = target->as.grouping.inner;
    }
    if (!target || target->kind != AST_EXPR_IDENTIFIER || !target_symbol) {
        return true;
    }
    lambda = tc_symbol_lambda_declaration(target_symbol);
    if (!lambda) {
        return true;
    }
    name = target_symbol->name ? target_symbol->name : "<anonymous>";
    if (target_symbol->kind == SYMBOL_KIND_TOP_LEVEL_BINDING) {
        tc_set_error_at(checker, target->source_span, &target_symbol->declaration_span,
                        "Cannot %s '%s': it is a function declared at the top level, not a variable. To switch between functions, hold one in a variable, as in 'var current = %s;', and change that.",
                        action, name, name);
        return false;
    }
    for (i = 0; i < lambda->as.lambda.parameters.count; i++) {
        if (lambda->as.lambda.parameters.items[i].default_expr) {
            tc_set_error_at(checker, target->source_span, &target_symbol->declaration_span,
                            "Cannot %s '%s': it is declared with default arguments, which belong to the function it was declared with. Hold the function in a second variable, as in 'var current = %s;', and change that.",
                            action, name, name);
            return false;
        }
    }
    return true;
}
