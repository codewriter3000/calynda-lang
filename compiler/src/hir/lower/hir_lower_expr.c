#include "hir_internal.h"
#include "../../surface/builtins.h"

#include <stdlib.h>
#include <string.h>

static bool hr_init_helper_callable(HirBuildContext *context,
                                    HirExpression *symbol_expr,
                                    const char *name,
                                    CheckedType return_type,
                                    const CheckedType *parameter_types,
                                    size_t parameter_count,
                                    AstSourceSpan source_span) {
    size_t i;

    (void)context;

    if (!symbol_expr || !name) {
        return false;
    }

    symbol_expr->kind = HIR_EXPR_SYMBOL;
    symbol_expr->type = return_type;
    symbol_expr->is_callable = true;
    symbol_expr->source_span = source_span;
    symbol_expr->as.symbol.name = ast_copy_text(name);
    symbol_expr->as.symbol.kind = SYMBOL_KIND_IMPORT;
    symbol_expr->as.symbol.type = return_type;
    symbol_expr->as.symbol.source_span = source_span;
    symbol_expr->callable_signature.return_type = return_type;
    symbol_expr->callable_signature.parameter_count = parameter_count;
    symbol_expr->callable_signature.has_parameter_types = true;

    if (!symbol_expr->as.symbol.name) {
        return false;
    }

    if (parameter_count == 0) {
        return true;
    }

    symbol_expr->callable_signature.parameter_types =
        calloc(parameter_count, sizeof(*symbol_expr->callable_signature.parameter_types));
    if (!symbol_expr->callable_signature.parameter_types) {
        return false;
    }

    for (i = 0; i < parameter_count; i++) {
        symbol_expr->callable_signature.parameter_types[i] = parameter_types[i];
    }

    return true;
}

static HirExpression *hr_make_helper_symbol(HirBuildContext *context,
                                            const char *name,
                                            CheckedType return_type,
                                            const CheckedType *parameter_types,
                                            size_t parameter_count,
                                            AstSourceSpan source_span) {
    HirExpression *symbol_expr = hr_expression_new(HIR_EXPR_SYMBOL);

    if (!symbol_expr) {
        return NULL;
    }

    if (!hr_init_helper_callable(context, symbol_expr, name, return_type,
                                 parameter_types, parameter_count, source_span)) {
        hir_expression_free(symbol_expr);
        return NULL;
    }

    return symbol_expr;
}

static HirExpression *hr_make_string_literal_expression(HirBuildContext *context,
                                                        const char *text,
                                                        AstSourceSpan source_span) {
    HirExpression *literal_expr = hr_expression_new(HIR_EXPR_LITERAL);
    size_t text_length = text ? strlen(text) : 0;

    if (!literal_expr) {
        return NULL;
    }

    literal_expr->type =
        (CheckedType){ .kind = CHECKED_TYPE_VALUE, .primitive = AST_PRIMITIVE_STRING };
    literal_expr->source_span = source_span;
    literal_expr->as.literal.kind = AST_LITERAL_STRING;
    literal_expr->as.literal.as.text = malloc(text_length + 3);
    if (literal_expr->as.literal.as.text) {
        literal_expr->as.literal.as.text[0] = '"';
        if (text_length > 0) {
            memcpy(literal_expr->as.literal.as.text + 1, text, text_length);
        }
        literal_expr->as.literal.as.text[text_length + 1] = '"';
        literal_expr->as.literal.as.text[text_length + 2] = '\0';
    }
    if (!literal_expr->as.literal.as.text) {
        hir_expression_free(literal_expr);
        hr_set_error(context,
                     source_span,
                     NULL,
                     "Out of memory while lowering helper type metadata.");
        return NULL;
    }

    return literal_expr;
}

static HirExpression *hr_make_zero_integer_literal_expression(HirBuildContext *context,
                                                              AstSourceSpan source_span) {
    HirExpression *literal_expr = hr_expression_new(HIR_EXPR_LITERAL);

    if (!literal_expr) {
        return NULL;
    }

    literal_expr->type =
        (CheckedType){ .kind = CHECKED_TYPE_VALUE, .primitive = AST_PRIMITIVE_INT32 };
    literal_expr->source_span = source_span;
    literal_expr->as.literal.kind = AST_LITERAL_INTEGER;
    literal_expr->as.literal.as.text = ast_copy_text("0");
    if (!literal_expr->as.literal.as.text) {
        hir_expression_free(literal_expr);
        hr_set_error(context,
                     source_span,
                     NULL,
                     "Out of memory while lowering integer literal.");
        return NULL;
    }

    return literal_expr;
}

static HirExpression *hr_make_zero_float_literal_expression(HirBuildContext *context,
                                                            CheckedType type,
                                                            AstSourceSpan source_span) {
    HirExpression *literal_expr = hr_expression_new(HIR_EXPR_LITERAL);

    if (!literal_expr) {
        return NULL;
    }

    literal_expr->type = type;
    literal_expr->source_span = source_span;
    literal_expr->as.literal.kind = AST_LITERAL_FLOAT;
    literal_expr->as.literal.as.text = ast_copy_text("0.0");
    if (!literal_expr->as.literal.as.text) {
        hir_expression_free(literal_expr);
        hr_set_error(context,
                     source_span,
                     NULL,
                     "Out of memory while lowering float literal.");
        return NULL;
    }

    return literal_expr;
}

static HirExpression *hr_make_false_literal_expression(HirBuildContext *context,
                                                       CheckedType type,
                                                       AstSourceSpan source_span) {
    HirExpression *literal_expr = hr_expression_new(HIR_EXPR_LITERAL);

    (void)context;

    if (!literal_expr) {
        return NULL;
    }

    literal_expr->type = type;
    literal_expr->source_span = source_span;
    literal_expr->as.literal.kind = AST_LITERAL_BOOL;
    literal_expr->as.literal.as.bool_value = false;
    return literal_expr;
}

static HirExpression *hr_make_null_literal_expression(HirBuildContext *context,
                                                      CheckedType type,
                                                      AstSourceSpan source_span) {
    HirExpression *literal_expr = hr_expression_new(HIR_EXPR_LITERAL);

    (void)context;

    if (!literal_expr) {
        return NULL;
    }

    literal_expr->type = type;
    literal_expr->source_span = source_span;
    literal_expr->as.literal.kind = AST_LITERAL_NULL;
    return literal_expr;
}

HirExpression *hr_make_default_initializer_expression(HirBuildContext *context,
                                                      CheckedType type,
                                                      AstSourceSpan source_span) {
    if (!context) {
        return NULL;
    }

    if (type.kind == CHECKED_TYPE_VALUE && type.array_depth == 0) {
        switch (type.primitive) {
        case AST_PRIMITIVE_BOOL:
            return hr_make_false_literal_expression(context, type, source_span);
        case AST_PRIMITIVE_STRING:
            return hr_make_null_literal_expression(context, type, source_span);
        case AST_PRIMITIVE_FLOAT32:
        case AST_PRIMITIVE_FLOAT64:
            return hr_make_zero_float_literal_expression(context, type, source_span);
        default: {
            HirExpression *literal_expr = hr_make_zero_integer_literal_expression(context,
                                                                                  source_span);
            if (literal_expr) {
                literal_expr->type = type;
            }
            return literal_expr;
        }
        }
    }

    return hr_make_null_literal_expression(context, type, source_span);
}

static HirExpression *hr_make_index_expression(HirBuildContext *context,
                                               const AstExpression *expression,
                                               CheckedType result_type,
                                               HirExpression *target,
                                               HirExpression *index) {
    HirExpression *index_expr = hr_expression_new(HIR_EXPR_INDEX);
    AstSourceSpan source_span = expression ? expression->source_span : (AstSourceSpan){0};

    if (!index_expr) {
        hr_set_error(context,
                     source_span,
                     NULL,
                     "Out of memory while lowering builtin index expression.");
        return NULL;
    }

    index_expr->type = result_type;
    index_expr->source_span = source_span;
    index_expr->as.index.target = target;
    index_expr->as.index.index = index;
    return index_expr;
}

static bool hr_format_helper_type_text(const TypeCheckInfo *info,
                                       char *buffer,
                                       size_t buffer_size) {
    size_t written;

    if (!info || !buffer || buffer_size == 0) {
        return false;
    }

    /* A function's type is recorded as its return type plus a flag; as a
     * value it is a function, which is also what an untyped one reports. */
    if (info->is_callable && hr_info_type(info).kind != CHECKED_TYPE_EXTERNAL) {
        written = (size_t)snprintf(buffer, buffer_size, "function");
        return written < buffer_size;
    }

    /* A `num` value is an integer widened to 64 bits. */
    if (hr_info_type(info).kind == CHECKED_TYPE_NAMED && hr_info_type(info).name &&
        hr_info_type(info).array_depth == 0 && calynda_builtin_is_constraint_type(hr_info_type(info).name)) {
        written = (size_t)snprintf(buffer, buffer_size, "int64");
        return written < buffer_size;
    }

    if (hr_info_type(info).kind == CHECKED_TYPE_NAMED &&
        hr_info_type(info).name &&
        hr_info_type(info).generic_arg_count == 1 &&
        info->has_first_generic_arg) {
        char generic_text[64];
        size_t i;

        if (!checked_type_to_string(info->first_generic_arg_type,
                                    generic_text,
                                    sizeof(generic_text))) {
            return false;
        }

        written = (size_t)snprintf(buffer,
                                   buffer_size,
                                   "%s<%s>",
                                   hr_info_type(info).name,
                                   generic_text);
        if (written >= buffer_size) {
            return false;
        }

        for (i = 0; i < hr_info_type(info).array_depth; i++) {
            written += (size_t)snprintf(buffer + written,
                                        buffer_size - written,
                                        "[]");
            if (written >= buffer_size) {
                return false;
            }
        }
        return true;
    }

    /* The untyped array is written arr<?> in source, so report it that way. */
    if (hr_info_type(info).kind == CHECKED_TYPE_NAMED && hr_info_type(info).name &&
        strcmp(hr_info_type(info).name, "arr") == 0 && hr_info_type(info).array_depth == 0) {
        return (size_t)snprintf(buffer, buffer_size, "arr<?>") < buffer_size;
    }

    return checked_type_to_string(hr_info_type(info), buffer, buffer_size);
}

static bool hr_is_builtin_type_query_call(HirBuildContext *context,
                                          const AstExpression *expression,
                                          const char **helper_name_out) {
    const AstExpression *callee;

    if (!context || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee) {
        return false;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        symbol_table_resolve_identifier(context->symbols, callee) != NULL ||
        !callee->as.identifier) {
        return false;
    }

    {
        const CalyndaBuiltinFunction *builtin = calynda_builtin_function(callee->as.identifier);

        if (builtin && builtin->kind == CALYNDA_BUILTIN_QUERY) {
            *helper_name_out = builtin->helper;
            return true;
        }
    }

    return false;
}

static bool hr_is_builtin_fence_call(HirBuildContext *context,
                                     const AstExpression *expression) {
    const AstExpression *callee;

    if (!context || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee) {
        return false;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        symbol_table_resolve_identifier(context->symbols, callee) != NULL ||
        !callee->as.identifier) {
        return false;
    }

    return strcmp(callee->as.identifier, "fence") == 0 &&
           expression->as.call.arguments.count == 0;
}

static const char *hr_builtin_cache_helper_name(HirBuildContext *context,
                                                const AstExpression *expression) {
    const AstExpression *callee;

    if (!context || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee) {
        return NULL;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        symbol_table_resolve_identifier(context->symbols, callee) != NULL ||
        !callee->as.identifier) {
        return NULL;
    }

    {
        const CalyndaBuiltinFunction *builtin = calynda_builtin_function(callee->as.identifier);

        if (builtin && builtin->kind == CALYNDA_BUILTIN_SYSTEM &&
            strncmp(builtin->name, "cache", 5) == 0 &&
            expression->as.call.arguments.count == builtin->arity) {
            return builtin->helper;
        }
    }

    return NULL;
}

static HirExpression *hr_make_helper_call(HirBuildContext *context,
                                          const AstExpression *expression,
                                          const char *helper_name,
                                          CheckedType return_type,
                                          HirExpression **arguments,
                                          size_t argument_count) {
    HirExpression *call_expr;
    HirExpression *callee;
    size_t i;
    /* Support up to 4 parameters (current max for these helpers). */
    CheckedType parameter_types[4];

    if (!expression || (!arguments && argument_count != 0)) {
        return NULL;
    }

    for (i = 0; i < argument_count && i < 4; i++) {
        parameter_types[i] = arguments[i]->type;
    }

    callee = hr_make_helper_symbol(context,
                                   helper_name,
                                   return_type,
                                   argument_count > 0 ? parameter_types : NULL,
                                   argument_count,
                                   expression->source_span);
    if (!callee) {
        hr_set_error(context,
                     expression->source_span,
                     NULL,
                     "Out of memory while lowering helper call.");
        return NULL;
    }

    call_expr = hr_expression_new(HIR_EXPR_CALL);
    if (!call_expr) {
        hir_expression_free(callee);
        hr_set_error(context,
                     expression->source_span,
                     NULL,
                     "Out of memory while lowering helper call.");
        return NULL;
    }

    call_expr->type = return_type;
    call_expr->source_span = expression->source_span;
    call_expr->as.call.callee = callee;
    for (i = 0; i < argument_count; i++) {
        if (!hr_append_argument(&call_expr->as.call, arguments[i])) {
            while (i > 0) {
                i--;
                call_expr->as.call.arguments[i] = NULL;
            }
            hir_expression_free(call_expr);
            hr_set_error(context,
                         expression->source_span,
                         NULL,
                         "Out of memory while lowering helper call.");
            return NULL;
        }
    }

    return call_expr;
}

static const char *hr_builtin_sequence_name(HirBuildContext *context,
                                            const AstExpression *expression) {
    const AstExpression *callee;

    if (!context || !expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee || expression->as.call.arguments.count != 1) {
        return NULL;
    }

    callee = expression->as.call.callee;
    if (callee->kind != AST_EXPR_IDENTIFIER ||
        symbol_table_resolve_identifier(context->symbols, callee) != NULL ||
        !callee->as.identifier) {
        return NULL;
    }

    return (strcmp(callee->as.identifier, "car") == 0 ||
            strcmp(callee->as.identifier, "cdr") == 0)
               ? callee->as.identifier
               : NULL;
}

static HirExpression *hr_lower_builtin_sequence_call(HirBuildContext *context,
                                                     const AstExpression *expression,
                                                     const TypeCheckInfo *info,
                                                     const char *builtin_name) {
    const AstExpression *argument_expression;
    const TypeCheckInfo *argument_info;
    CheckedType argument_type;
    HirExpression *argument;
    HirExpression *arguments[1];

    if (!context || !expression || !info || !builtin_name ||
        expression->kind != AST_EXPR_CALL ||
        expression->as.call.arguments.count != 1) {
        return NULL;
    }

    argument_expression = expression->as.call.arguments.items[0];
    argument_info = type_checker_get_expression_info(context->checker, argument_expression);
    if (!argument_info) {
        hr_set_error(context,
                     argument_expression->source_span,
                     NULL,
                     "Internal error: missing type info for builtin sequence argument.");
        return NULL;
    }

    argument_type = hr_info_type(argument_info);
    argument = hr_lower_expression(context, argument_expression);
    if (!argument) {
        return NULL;
    }

    if (argument_type.kind == CHECKED_TYPE_VALUE &&
        argument_type.primitive == AST_PRIMITIVE_STRING &&
        argument_type.array_depth == 0) {
        if (strcmp(builtin_name, "car") == 0) {
            HirExpression *zero = hr_make_zero_integer_literal_expression(
                context,
                argument_expression->source_span);
            HirExpression *index_expr;

            if (!zero) {
                hir_expression_free(argument);
                return NULL;
            }

            index_expr = hr_make_index_expression(context,
                                                  expression,
                                                  hr_info_type(info),
                                                  argument,
                                                  zero);
            if (!index_expr) {
                hir_expression_free(argument);
                hir_expression_free(zero);
                return NULL;
            }

            return index_expr;
        }

        arguments[0] = argument;
        return hr_make_helper_call(context,
                                   expression,
                                   "__calynda_rt_string_cdr",
                                   hr_info_type(info),
                                   arguments,
                                   1);
    }

    arguments[0] = argument;
    return hr_make_helper_call(context,
                               expression,
                               strcmp(builtin_name, "car") == 0
                                   ? "__calynda_rt_array_car"
                                   : "__calynda_rt_array_cdr",
                               hr_info_type(info),
                               arguments,
                               1);
}

static bool hr_is_builtin_mutex_new_call(const AstExpression *expression) {
    return expression &&
           expression->kind == AST_EXPR_CALL &&
           expression->as.call.callee &&
           expression->as.call.callee->kind == AST_EXPR_MEMBER &&
           expression->as.call.arguments.count == 0 &&
           expression->as.call.callee->as.member.target &&
           expression->as.call.callee->as.member.target->kind == AST_EXPR_IDENTIFIER &&
           expression->as.call.callee->as.member.target->as.identifier &&
           strcmp(expression->as.call.callee->as.member.target->as.identifier, "Mutex") == 0 &&
           strcmp(expression->as.call.callee->as.member.member, "new") == 0;
}

/*
 * Detect Atomic.new(value) — syntactic: callee is `Atomic.new`, one argument.
 * The type checker may not know about Atomic yet; we pattern-match the AST
 * node directly so HIR lowering can redirect to the runtime helper.
 */
static bool hr_is_builtin_atomic_new_call(const AstExpression *expression) {
    return expression &&
           expression->kind == AST_EXPR_CALL &&
           expression->as.call.callee &&
           expression->as.call.callee->kind == AST_EXPR_MEMBER &&
           expression->as.call.arguments.count == 1 &&
           expression->as.call.callee->as.member.target &&
           expression->as.call.callee->as.member.target->kind == AST_EXPR_IDENTIFIER &&
           expression->as.call.callee->as.member.target->as.identifier &&
           strcmp(expression->as.call.callee->as.member.target->as.identifier, "Atomic") == 0 &&
           strcmp(expression->as.call.callee->as.member.member, "new") == 0;
}

static bool hr_is_builtin_thread_or_mutex_call(HirBuildContext *context,
                                               const AstExpression *expression,
                                               const char **helper_name_out) {
    const AstExpression *member_target;
    const TypeCheckInfo *target_info;
    CheckedType target_type;

    if (!expression || expression->kind != AST_EXPR_CALL ||
        !expression->as.call.callee ||
        expression->as.call.callee->kind != AST_EXPR_MEMBER) {
        return false;
    }

    if (hr_is_builtin_mutex_new_call(expression)) {
        if (helper_name_out) {
            *helper_name_out = "__calynda_rt_mutex_new";
        }
        return true;
    }

    /* Atomic.new(value) handled separately in hr_lower_expression */

    member_target = expression->as.call.callee->as.member.target;
    target_info = type_checker_get_expression_info(context->checker, member_target);
    if (!target_info) {
        return false;
    }
    target_type = hr_info_type(target_info);

    /* Thread methods */
    if (target_type.kind == CHECKED_TYPE_NAMED && target_type.name &&
        strcmp(target_type.name, "Thread") == 0) {
        if (expression->as.call.arguments.count == 0) {
            if (strcmp(expression->as.call.callee->as.member.member, "join") == 0) {
                if (helper_name_out) {
                    *helper_name_out = "__calynda_rt_thread_join";
                }
                return true;
            }
            if (strcmp(expression->as.call.callee->as.member.member, "cancel") == 0) {
                if (helper_name_out) {
                    *helper_name_out = "__calynda_rt_thread_cancel";
                }
                return true;
            }
        }
    }

    /* Mutex methods */
    if (target_type.kind == CHECKED_TYPE_NAMED && target_type.name &&
        strcmp(target_type.name, "Mutex") == 0) {
        if (expression->as.call.arguments.count == 0) {
            if (strcmp(expression->as.call.callee->as.member.member, "lock") == 0) {
                if (helper_name_out) {
                    *helper_name_out = "__calynda_rt_mutex_lock";
                }
                return true;
            }
            if (strcmp(expression->as.call.callee->as.member.member, "unlock") == 0) {
                if (helper_name_out) {
                    *helper_name_out = "__calynda_rt_mutex_unlock";
                }
                return true;
            }
        }
    }

    /* Future methods */
    if (target_type.kind == CHECKED_TYPE_NAMED && target_type.name &&
        strcmp(target_type.name, "Future") == 0) {
        if (expression->as.call.arguments.count == 0) {
            if (strcmp(expression->as.call.callee->as.member.member, "get") == 0) {
                if (helper_name_out) {
                    *helper_name_out = "__calynda_rt_future_get";
                }
                return true;
            }
            if (strcmp(expression->as.call.callee->as.member.member, "cancel") == 0) {
                if (helper_name_out) {
                    *helper_name_out = "__calynda_rt_future_cancel";
                }
                return true;
            }
        }
    }

    /* Atomic methods: load/store/exchange dispatched on Atomic type */
    if (target_type.kind == CHECKED_TYPE_NAMED && target_type.name &&
        strcmp(target_type.name, "Atomic") == 0) {
        if (expression->as.call.arguments.count == 0 &&
            strcmp(expression->as.call.callee->as.member.member, "load") == 0) {
            if (helper_name_out) {
                *helper_name_out = "__calynda_rt_atomic_load";
            }
            return true;
        }
        if (expression->as.call.arguments.count == 1 &&
            strcmp(expression->as.call.callee->as.member.member, "store") == 0) {
            if (helper_name_out) {
                *helper_name_out = "__calynda_rt_atomic_store";
            }
            return true;
        }
        if (expression->as.call.arguments.count == 1 &&
            strcmp(expression->as.call.callee->as.member.member, "exchange") == 0) {
            if (helper_name_out) {
                *helper_name_out = "__calynda_rt_atomic_exchange";
            }
            return true;
        }
    }

    return false;
}

static bool hr_program_has_boot_entry(const HirBuildContext *context) {
    size_t i;

    if (!context || !context->ast_program) {
        return false;
    }

    for (i = 0; i < context->ast_program->top_level_count; i++) {
        const AstTopLevelDecl *decl = context->ast_program->top_level_decls[i];

        if (decl &&
            decl->kind == AST_TOP_LEVEL_START &&
            decl->as.start_decl.is_boot) {
            return true;
        }
    }

    return false;
}

/* Wraps `inner` in a cast to string unless it already is one. Takes
 * ownership of `inner`; returns NULL (with the error set) on failure. */
static HirExpression *hr_wrap_in_string_conversion(HirBuildContext *context,
                                                   const AstExpression *expression,
                                                   HirExpression *inner) {
    HirExpression *cast_expr;
    CheckedType string_type = (CheckedType){ .kind = CHECKED_TYPE_VALUE, .primitive = AST_PRIMITIVE_STRING };

    if (inner->type.kind == CHECKED_TYPE_VALUE &&
        inner->type.primitive == AST_PRIMITIVE_STRING &&
        inner->type.array_depth == 0) {
        return inner;
    }

    cast_expr = hr_expression_new(HIR_EXPR_CAST);
    if (!cast_expr) {
        hir_expression_free(inner);
        hr_set_error(context,
                     expression->source_span,
                     NULL,
                     "Out of memory while lowering a string conversion.");
        return NULL;
    }
    cast_expr->type = string_type;
    cast_expr->source_span = expression->source_span;
    cast_expr->as.cast.target_type = string_type;
    cast_expr->as.cast.expression = inner;
    return cast_expr;
}

static bool hr_try_lower_freestanding_import_member_call(HirBuildContext *context,
                                                         const AstExpression *expression,
                                                         const TypeCheckInfo *info,
                                                         HirExpression **lowered_out) {
    const AstExpression *callee;
    const AstExpression *target;
    const Symbol *target_symbol;
    const char *helper_name;
    const char *member_name = NULL;
    HirExpression *arguments[1];
    bool is_boot;

    if (lowered_out) {
        *lowered_out = NULL;
    }
    is_boot = hr_program_has_boot_entry(context);
    if (!context || !expression || !info || !lowered_out ||
        expression->kind != AST_EXPR_CALL) {
        return false;
    }

    callee = expression->as.call.callee;
    while (callee && callee->kind == AST_EXPR_GROUPING) {
        callee = callee->as.grouping.inner;
    }
    if (!callee) {
        return false;
    }

    if (callee->kind == AST_EXPR_IDENTIFIER) {
        /* `import io.stdlib.{print};` or `import io.stdlib.*;` then `print(x)`. */
        target_symbol = symbol_table_resolve_identifier(context->symbols, callee);
        if (!target_symbol ||
            target_symbol->kind != SYMBOL_KIND_IMPORT ||
            !target_symbol->qualified_name) {
            return false;
        }
        if (strcmp(target_symbol->qualified_name, "io.stdlib.print") == 0) {
            member_name = "print";
        } else if (strcmp(target_symbol->qualified_name, "io.stdlib.input") == 0) {
            member_name = "input";
        } else {
            return false;
        }
    } else if (callee->kind == AST_EXPR_MEMBER) {
        /* `import io.stdlib;` then `stdlib.print(x)`. */
        target = callee->as.member.target;
        if (!target || target->kind != AST_EXPR_IDENTIFIER) {
            return false;
        }

        target_symbol = symbol_table_resolve_identifier(context->symbols, target);
        member_name = callee->as.member.member;
        if (!target_symbol ||
            (target_symbol->kind != SYMBOL_KIND_IMPORT &&
             target_symbol->kind != SYMBOL_KIND_PACKAGE) ||
            !target_symbol->qualified_name ||
            !member_name ||
            strcmp(target_symbol->qualified_name, "io.stdlib") != 0 ||
            (strcmp(member_name, "print") != 0 &&
             strcmp(member_name, "input") != 0)) {
            return false;
        }
    } else {
        return false;
    }

    if (expression->as.call.arguments.count > 1 && !is_boot) {
        /* Hosted code keeps the dynamic call for other arities. */
        return false;
    }
    if (expression->as.call.arguments.count > 1) {
        const char *fn_name = member_name;
        hr_set_error(context,
                     expression->source_span,
                     &target_symbol->declaration_span,
                     "Freestanding boot() code supports io.stdlib.%s with 0 or 1 argument, but got %zu.",
                     fn_name ? fn_name : "?",
                     expression->as.call.arguments.count);
        return true;
    }

    if (strcmp(member_name, "input") == 0) {
        helper_name = expression->as.call.arguments.count == 0
            ? "__calynda_rt_stdlib_input0"
            : "__calynda_rt_stdlib_input1";
    } else {
        helper_name = expression->as.call.arguments.count == 0
            ? "__calynda_rt_stdlib_print0"
            : "__calynda_rt_stdlib_print1";
    }
    if (expression->as.call.arguments.count == 0) {
        *lowered_out = hr_make_helper_call(context,
                                           expression,
                                           helper_name,
                                           hr_info_type(info),
                                           NULL,
                                           0);
        return true;
    }

    arguments[0] = hr_lower_expression(context, expression->as.call.arguments.items[0]);
    if (!arguments[0]) {
        return true;
    }
    if (!is_boot) {
        /*
         * Hosted programs convert the argument to a string here, where its
         * static type is known, so the runtime never has to guess what kind
         * of value it was handed. (The boot runtime has no string
         * conversion; boot code passes the value through unchanged.)
         */
        arguments[0] = hr_wrap_in_string_conversion(context, expression, arguments[0]);
        if (!arguments[0]) {
            return true;
        }
    }

    *lowered_out = hr_make_helper_call(context,
                                       expression,
                                       helper_name,
                                       hr_info_type(info),
                                       arguments,
                                       1);
    return true;
}

HirExpression *hr_lower_expression(HirBuildContext *context,
                                   const AstExpression *expression) {
    const TypeCheckInfo *info;
    HirExpression *hir_expression;

    if (!expression) {
        return NULL;
    }

    if (expression->kind == AST_EXPR_GROUPING) {
        return hr_lower_expression(context, expression->as.grouping.inner);
    }

    info = type_checker_get_expression_info(context->checker, expression);
    if (!info) {
        hr_set_error(context,
                     expression->source_span,
                     NULL,
                     "Internal error: missing type info for expression during HIR lowering.");
        return NULL;
    }

    if (expression->kind == AST_EXPR_MEMORY_OP) {
        return hr_lower_memory_expression(context, expression, info);
    }

    if (expression->kind == AST_EXPR_CALL) {
        const char *helper_name = NULL;
        const char *builtin_name = hr_builtin_sequence_name(context, expression);
        const char *cache_helper_name = hr_builtin_cache_helper_name(context, expression);

        if (hr_is_builtin_fence_call(context, expression)) {
            return hr_make_helper_call(context,
                                       expression,
                                       "__calynda_rt_fence",
                                       hr_info_type(info),
                                       NULL,
                                       0);
        }

        if (cache_helper_name) {
            HirExpression *arguments[1] = { NULL };

            if (expression->as.call.arguments.count == 1) {
                arguments[0] = hr_lower_expression(context,
                                                   expression->as.call.arguments.items[0]);
                if (!arguments[0]) {
                    return NULL;
                }
            }

            return hr_make_helper_call(context,
                                       expression,
                                       cache_helper_name,
                                       hr_info_type(info),
                                       arguments,
                                       expression->as.call.arguments.count);
        }

        if (hr_is_builtin_type_query_call(context, expression, &helper_name)) {
            HirExpression *arguments[4] = { NULL, NULL, NULL, NULL };
            size_t lowered_argument_count =
                strcmp(helper_name, "__calynda_issametype") == 0 ? 4 : 2;
            size_t argument_index;

            for (argument_index = 0;
                 argument_index < expression->as.call.arguments.count;
                 argument_index++) {
                char type_text[128];
                const TypeCheckInfo *argument_info =
                    type_checker_get_expression_info(context->checker,
                                                     expression->as.call.arguments.items[argument_index]);

                if (!argument_info ||
                    !hr_format_helper_type_text(argument_info,
                                               type_text,
                                               sizeof(type_text))) {
                    while (argument_index > 0) {
                        argument_index--;
                        hir_expression_free(arguments[argument_index * 2]);
                        hir_expression_free(arguments[argument_index * 2 + 1]);
                    }
                    hr_set_error(context,
                                 expression->source_span,
                                 NULL,
                                 "Internal error: missing helper type metadata during HIR lowering.");
                    return NULL;
                }

                arguments[argument_index * 2] =
                    hr_lower_expression(context, expression->as.call.arguments.items[argument_index]);
                if (!arguments[argument_index * 2]) {
                    while (argument_index > 0) {
                        argument_index--;
                        hir_expression_free(arguments[argument_index * 2]);
                        hir_expression_free(arguments[argument_index * 2 + 1]);
                    }
                    return NULL;
                }

                arguments[argument_index * 2 + 1] =
                    hr_make_string_literal_expression(context,
                                                      type_text,
                                                      expression->as.call.arguments.items[argument_index]->source_span);
                if (!arguments[argument_index * 2 + 1]) {
                    hir_expression_free(arguments[argument_index * 2]);
                    arguments[argument_index * 2] = NULL;
                    while (argument_index > 0) {
                        argument_index--;
                        hir_expression_free(arguments[argument_index * 2]);
                        hir_expression_free(arguments[argument_index * 2 + 1]);
                    }
                    return NULL;
                }
            }

            return hr_make_helper_call(context,
                                       expression,
                                       helper_name,
                                       hr_info_type(info),
                                       arguments,
                                       lowered_argument_count);
        }

        if (builtin_name) {
            return hr_lower_builtin_sequence_call(context,
                                                  expression,
                                                  info,
                                                  builtin_name);
        }
    }

    if (expression->kind == AST_EXPR_SPAWN) {
        HirExpression *argument = hr_lower_expression(context, expression->as.spawn.callable);
        HirExpression *arguments[1];
        const char *helper_name = "__calynda_rt_thread_spawn";

        if (!argument) {
            return NULL;
        }
        if (hr_info_type(info).kind == CHECKED_TYPE_NAMED &&
            hr_info_type(info).name &&
            strcmp(hr_info_type(info).name, "Future") == 0) {
            helper_name = "__calynda_rt_future_spawn";
        }
        arguments[0] = argument;
        return hr_make_helper_call(context,
                                   expression,
                                   helper_name,
                                   hr_info_type(info),
                                   arguments,
                                   1);
    }

    if (hr_is_builtin_mutex_new_call(expression)) {
        return hr_make_helper_call(context,
                                   expression,
                                   "__calynda_rt_mutex_new",
                                   hr_info_type(info),
                                   NULL,
                                   0);
    }

    if (hr_is_builtin_atomic_new_call(expression)) {
        HirExpression *argument =
            hr_lower_expression(context, expression->as.call.arguments.items[0]);
        HirExpression *arguments[1];

        if (!argument) {
            return NULL;
        }
        arguments[0] = argument;
        return hr_make_helper_call(context,
                                   expression,
                                   "__calynda_rt_atomic_new",
                                   hr_info_type(info),
                                    arguments,
                                    1);
    }

    if (expression->kind == AST_EXPR_CALL) {
        HirExpression *freestanding_import_call = NULL;

        if (hr_try_lower_freestanding_import_member_call(context,
                                                         expression,
                                                         info,
                                                         &freestanding_import_call)) {
            return freestanding_import_call;
        }
    }

    if (expression->kind == AST_EXPR_CALL && expression->as.call.callee &&
        expression->as.call.callee->kind == AST_EXPR_MEMBER) {
        const char *helper_name = NULL;
        if (hr_is_builtin_thread_or_mutex_call(context, expression, &helper_name)) {
            /* Determine how many arguments the helper takes:
             *   - target value is always argument[0]
             *   - single extra call argument (if any) is argument[1] */
            size_t extra_arg_count = expression->as.call.arguments.count;
            HirExpression *arg_target;
            HirExpression *arguments[2];

            arg_target = hr_lower_expression(context,
                                             expression->as.call.callee->as.member.target);
            if (!arg_target) {
                return NULL;
            }
            arguments[0] = arg_target;

            if (extra_arg_count == 1) {
                HirExpression *extra_arg =
                    hr_lower_expression(context,
                                        expression->as.call.arguments.items[0]);
                if (!extra_arg) {
                    hir_expression_free(arg_target);
                    return NULL;
                }
                arguments[1] = extra_arg;
                return hr_make_helper_call(context,
                                           expression,
                                           helper_name,
                                           hr_info_type(info),
                                           arguments,
                                           2);
            }

            return hr_make_helper_call(context,
                                       expression,
                                       helper_name,
                                       hr_info_type(info),
                                       arguments,
                                       1);
        }
    }

    switch (expression->kind) {
    case AST_EXPR_LITERAL:
        hir_expression = hr_expression_new(expression->as.literal.kind == AST_LITERAL_TEMPLATE
                                               ? HIR_EXPR_TEMPLATE
                                               : HIR_EXPR_LITERAL);
        break;
    case AST_EXPR_IDENTIFIER:
        hir_expression = hr_expression_new(HIR_EXPR_SYMBOL);
        break;
    case AST_EXPR_LAMBDA:
        hir_expression = hr_expression_new(HIR_EXPR_LAMBDA);
        break;
    case AST_EXPR_ASSIGNMENT:
        hir_expression = hr_expression_new(HIR_EXPR_ASSIGNMENT);
        break;
    case AST_EXPR_TERNARY:
        hir_expression = hr_expression_new(HIR_EXPR_TERNARY);
        break;
    case AST_EXPR_BINARY:
        hir_expression = hr_expression_new(HIR_EXPR_BINARY);
        break;
    case AST_EXPR_UNARY:
        hir_expression = hr_expression_new(HIR_EXPR_UNARY);
        break;
    case AST_EXPR_CALL:
        hir_expression = hr_expression_new(HIR_EXPR_CALL);
        break;
    case AST_EXPR_INDEX:
        hir_expression = hr_expression_new(HIR_EXPR_INDEX);
        break;
    case AST_EXPR_MEMBER:
        hir_expression = hr_expression_new(HIR_EXPR_MEMBER);
        break;
    case AST_EXPR_CAST:
        hir_expression = hr_expression_new(HIR_EXPR_CAST);
        break;
    case AST_EXPR_ARRAY_LITERAL:
        hir_expression = hr_expression_new(HIR_EXPR_ARRAY_LITERAL);
        break;
    case AST_EXPR_DISCARD:
        hir_expression = hr_expression_new(HIR_EXPR_DISCARD);
        break;
    case AST_EXPR_POST_INCREMENT:
        hir_expression = hr_expression_new(HIR_EXPR_POST_INCREMENT);
        break;
    case AST_EXPR_POST_DECREMENT:
        hir_expression = hr_expression_new(HIR_EXPR_POST_DECREMENT);
        break;
    case AST_EXPR_GROUPING:
    default:
        hir_expression = NULL;
        break;

    case AST_EXPR_NONLOCAL_RETURN:
        hir_expression = hr_expression_new(HIR_EXPR_NONLOCAL_RETURN);
        break;
    }

    if (!hir_expression) {
        hr_set_error(context,
                     expression->source_span,
                     NULL,
                     "Out of memory while lowering HIR expressions.");
        return NULL;
    }

    hir_expression->type = hr_info_type(info);
    hir_expression->is_callable = info->is_callable;
    hir_expression->source_span = expression->source_span;
    if (info->is_callable &&
        !hr_lower_callable_signature(context, info, &hir_expression->callable_signature)) {
        hir_expression_free(hir_expression);
        return NULL;
    }

    switch (expression->kind) {
    case AST_EXPR_LITERAL:
    case AST_EXPR_IDENTIFIER:
    case AST_EXPR_LAMBDA:
    case AST_EXPR_CALL:
    case AST_EXPR_MEMBER:
    case AST_EXPR_ARRAY_LITERAL:
        return hr_lower_expr_complex(context, expression, hir_expression, info);

    case AST_EXPR_ASSIGNMENT:
        hir_expression->as.assignment.operator = expression->as.assignment.operator;
        hir_expression->as.assignment.target = hr_lower_expression(context,
                                                                   expression->as.assignment.target);
        hir_expression->as.assignment.value = hr_lower_expression(context,
                                                                  expression->as.assignment.value);
        break;

    case AST_EXPR_TERNARY:
        hir_expression->as.ternary.condition = hr_lower_expression(context,
                                                                   expression->as.ternary.condition);
        hir_expression->as.ternary.then_branch = hr_lower_expression(context,
                                                                     expression->as.ternary.then_branch);
        hir_expression->as.ternary.else_branch = hr_lower_expression(context,
                                                                     expression->as.ternary.else_branch);
        break;

    case AST_EXPR_BINARY:
        hir_expression->as.binary.operator = expression->as.binary.operator;
        hir_expression->as.binary.left = hr_lower_expression(context, expression->as.binary.left);
        hir_expression->as.binary.right = hr_lower_expression(context, expression->as.binary.right);
        break;

    case AST_EXPR_UNARY:
        hir_expression->as.unary.operator = expression->as.unary.operator;
        hir_expression->as.unary.operand = hr_lower_expression(context,
                                                               expression->as.unary.operand);
        break;

    case AST_EXPR_INDEX:
        hir_expression->as.index.target = hr_lower_expression(context, expression->as.index.target);
        hir_expression->as.index.index = hr_lower_expression(context, expression->as.index.index);
        break;

    case AST_EXPR_CAST:
        hir_expression->as.cast.target_type = hr_info_type(info);
        hir_expression->as.cast.expression = hr_lower_expression(context,
                                                                 expression->as.cast.expression);
        break;

    case AST_EXPR_DISCARD:
        break;

    case AST_EXPR_POST_INCREMENT:
        hir_expression->as.post_increment.operand =
            hr_lower_expression(context, expression->as.post_increment.operand);
        break;

    case AST_EXPR_POST_DECREMENT:
        hir_expression->as.post_decrement.operand =
            hr_lower_expression(context, expression->as.post_decrement.operand);
        break;

    case AST_EXPR_GROUPING:
    default:
        hir_expression_free(hir_expression);
        return NULL;

    case AST_EXPR_NONLOCAL_RETURN:
        hir_expression->kind = HIR_EXPR_NONLOCAL_RETURN;
        if (expression->as.nonlocal_return_value) {
            hir_expression->as.nonlocal_return_value =
                hr_lower_expression(context, expression->as.nonlocal_return_value);
            if (!hir_expression->as.nonlocal_return_value) {
                hir_expression_free(hir_expression);
                return NULL;
            }
        }
        break;
    }

    if ((expression->kind == AST_EXPR_ASSIGNMENT &&
         (!hir_expression->as.assignment.target || !hir_expression->as.assignment.value)) ||
        (expression->kind == AST_EXPR_TERNARY &&
         (!hir_expression->as.ternary.condition ||
          !hir_expression->as.ternary.then_branch ||
          !hir_expression->as.ternary.else_branch)) ||
        (expression->kind == AST_EXPR_BINARY &&
         (!hir_expression->as.binary.left || !hir_expression->as.binary.right)) ||
        (expression->kind == AST_EXPR_UNARY && !hir_expression->as.unary.operand) ||
        (expression->kind == AST_EXPR_INDEX &&
         (!hir_expression->as.index.target || !hir_expression->as.index.index)) ||
        (expression->kind == AST_EXPR_CAST && !hir_expression->as.cast.expression) ||
        (expression->kind == AST_EXPR_POST_INCREMENT &&
         !hir_expression->as.post_increment.operand) ||
        (expression->kind == AST_EXPR_POST_DECREMENT &&
         !hir_expression->as.post_decrement.operand)) {
        hir_expression_free(hir_expression);
        return NULL;
    }

    return hir_expression;
}
