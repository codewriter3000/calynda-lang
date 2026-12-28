#include "parser_internal.h"

bool parser_parse_qualified_name(Parser *parser, AstQualifiedName *name) {
    ast_qualified_name_init(name);

    for (;;) {
        const Token *segment_token;
        char *segment;
        bool ok;

        if (!parser_check(parser, TOK_IDENTIFIER)) {
            parser_set_error(parser, *parser_current_token(parser),
                             "Expected identifier in qualified name.");
            ast_qualified_name_free(name);
            return false;
        }

        segment_token = parser_current_token(parser);
        segment = parser_copy_token_text(segment_token);
        if (!segment) {
            parser_set_oom_error(parser);
            ast_qualified_name_free(name);
            return false;
        }

        parser_extend_source_span(&name->source_span, segment_token);
        name->tail_span = parser_source_span(segment_token);

        ok = ast_qualified_name_append(name, segment);
        free(segment);
        if (!ok) {
            parser_set_oom_error(parser);
            ast_qualified_name_free(name);
            return false;
        }

        parser_advance(parser);
        if (!parser_check(parser, TOK_DOT)) {
            break;
        }
        /* Stop before '.' if followed by '*' or '{' (import wildcard / selective). */
        {
            const Token *after_dot = parser_token_at(parser, parser->current + 1);
            if (after_dot->type == TOK_STAR || after_dot->type == TOK_LBRACE) {
                break;
            }
        }
        parser_advance(parser); /* consume the '.' */
    }

    return true;
}

/* Zero or more `[]` or `[n]` after a type. Frees `type` on failure. */
static bool parse_array_dimensions(Parser *parser, AstType *type) {
    while (parser_match(parser, TOK_LBRACKET)) {
        if (parser_match(parser, TOK_INT_LIT)) {
            char *size_literal = parser_copy_token_text(parser_previous_token(parser));
            bool ok;

            if (!size_literal) {
                parser_set_oom_error(parser);
                ast_type_free(type);
                return false;
            }

            if (!parser_consume(parser, TOK_RBRACKET,
                                "Expected ']' after sized array dimension.")) {
                free(size_literal);
                ast_type_free(type);
                return false;
            }

            ok = ast_type_add_dimension(type, true, size_literal);
            free(size_literal);
            if (!ok) {
                parser_set_oom_error(parser);
                ast_type_free(type);
                return false;
            }
        } else {
            if (!parser_consume(parser, TOK_RBRACKET,
                                "Expected ']' after array dimension.")) {
                ast_type_free(type);
                return false;
            }

            if (!ast_type_add_dimension(type, false, NULL)) {
                parser_set_oom_error(parser);
                ast_type_free(type);
                return false;
            }
        }
    }
    return true;
}

/*
 * A function type, `(int32, string) -> bool`, or one in parentheses so that
 * it can be an array element: `((int32) -> int32)[]`. Both start with "(",
 * and which one it is shows only after the matching ")": a function type
 * continues with "->".
 *
 * A parameter is a type, `var` for an untyped parameter, or `Type...` for a
 * trailing variable-length one. Parameters are not named.
 */
static bool parse_function_type(Parser *parser, AstType *type) {
    AstType function_type;
    AstParameterList *parameters;
    const Token *open_token = parser_current_token(parser);
    bool only_plain_types = true;

    memset(&function_type, 0, sizeof(function_type));
    function_type.kind = AST_TYPE_FUNCTION;
    parameters = calloc(1, sizeof(*parameters));
    if (!parameters) {
        parser_set_oom_error(parser);
        return false;
    }
    ast_parameter_list_init(parameters);
    parameters->types_only = true;
    function_type.function_parameters = parameters;

    parser_advance(parser); /* ( */
    while (!parser_check(parser, TOK_RPAREN)) {
        AstParameter parameter;
        const Token *parameter_token = parser_current_token(parser);
        char name[32];

        memset(&parameter, 0, sizeof(parameter));
        parameter.name_span = parser_source_span(parameter_token);
        if (parser_match(parser, TOK_VAR)) {
            parameter.is_untyped = true;
            only_plain_types = false;
        } else if (!parser_parse_type(parser, &parameter.type)) {
            ast_type_free(&function_type);
            return false;
        }
        if (!parameter.is_untyped && parser_match(parser, TOK_ELLIPSIS)) {
            parameter.is_varargs = true;
            only_plain_types = false;
        }
        if (parser_check(parser, TOK_IDENTIFIER)) {
            parser_set_error(parser, *parser_current_token(parser),
                             "A function type lists parameter types only, as in (int32, string) -> bool. Remove the parameter name.");
            ast_type_free(&parameter.type);
            ast_type_free(&function_type);
            return false;
        }
        snprintf(name, sizeof(name), "argument %zu", parameters->count + 1);
        parameter.name = ast_copy_text(name);
        if (!parameter.name || !parser_add_parameter(parser, parameters, &parameter)) {
            if (!parameter.name) {
                parser_set_oom_error(parser);
                ast_type_free(&parameter.type);
            }
            ast_type_free(&function_type);
            return false;
        }
        if (parameters->items[parameters->count - 1].is_varargs) {
            break;
        }
        if (!parser_match(parser, TOK_COMMA)) {
            break;
        }
    }
    if (!parser_consume(parser, TOK_RPAREN, "Expected ')' after function type parameters.")) {
        ast_type_free(&function_type);
        return false;
    }

    if (!parser_match(parser, TOK_ARROW)) {
        /* "(" Type ")" with no arrow: parentheses around a function type. */
        if (parameters->count == 1 && only_plain_types &&
            parameters->items[0].type.kind == AST_TYPE_FUNCTION) {
            AstType inner = parameters->items[0].type;

            memset(&parameters->items[0].type, 0, sizeof(parameters->items[0].type));
            ast_type_free(&function_type);
            if (!parse_array_dimensions(parser, &inner)) {
                return false;
            }
            *type = inner;
            return true;
        }
        parser_set_error(parser, *open_token,
                         "Expected '->' and a return type after the parameter types of a function type.");
        ast_type_free(&function_type);
        return false;
    }

    function_type.function_return_type = calloc(1, sizeof(AstType));
    if (!function_type.function_return_type) {
        parser_set_oom_error(parser);
        ast_type_free(&function_type);
        return false;
    }
    if (!parser_parse_type(parser, function_type.function_return_type)) {
        free(function_type.function_return_type);
        function_type.function_return_type = NULL;
        ast_type_free(&function_type);
        return false;
    }
    *type = function_type;
    return true;
}

bool parser_parse_type(Parser *parser, AstType *type) {
    AstType parsed_type;

    memset(&parsed_type, 0, sizeof(parsed_type));

    if (parser_match(parser, TOK_VOID)) {
        ast_type_init_void(&parsed_type);
        *type = parsed_type;
        return true;
    }

    if (parser_check(parser, TOK_LPAREN)) {
        return parse_function_type(parser, type);
    }

    if (parser_match(parser, TOK_ARR) || parser_match(parser, TOK_PTR) ||
        parser_match(parser, TOK_MMIO)) {
        TokenType builtin_type = parser_previous_token(parser)->type;

        if (builtin_type == TOK_PTR) {
            parsed_type.kind = AST_TYPE_PTR;
        } else if (builtin_type == TOK_ARR) {
            parsed_type.kind = AST_TYPE_ARR;
        } else {
            ast_type_init_named(&parsed_type, "mmio");
            if (!parsed_type.name) {
                parser_set_oom_error(parser);
                return false;
            }
        }

        if (!parser_parse_generic_args(parser, &parsed_type)) {
            ast_type_free(&parsed_type);
            return false;
        }
        *type = parsed_type;
        return true;
    }

    if (parser_check(parser, TOK_IDENTIFIER)) {
        char *name = parser_copy_token_text(parser_current_token(parser));
        if (!name) {
            parser_set_oom_error(parser);
            return false;
        }
        parser_advance(parser);
        if (strcmp(name, "Thread") == 0) {
            ast_type_init_thread(&parsed_type);
        } else if (strcmp(name, "Mutex") == 0) {
            ast_type_init_mutex(&parsed_type);
        } else if (strcmp(name, "Future") == 0) {
            ast_type_init_future(&parsed_type);
        } else if (strcmp(name, "Atomic") == 0) {
            ast_type_init_atomic(&parsed_type);
        } else {
            ast_type_init_named(&parsed_type, name);
        }
        free(name);
        if (!parsed_type.name) {
            if (parsed_type.kind == AST_TYPE_THREAD || parsed_type.kind == AST_TYPE_MUTEX ||
                parsed_type.kind == AST_TYPE_FUTURE || parsed_type.kind == AST_TYPE_ATOMIC) {
                /* no-op */
            } else {
                parser_set_oom_error(parser);
                return false;
            }
        }
    } else if (parser_match(parser, TOK_CHECKED)) {
        /* 'checked' keyword used as a type-level marker in ptr<T, checked>. */
        ast_type_init_named(&parsed_type, "checked");
        if (!parsed_type.name) {
            parser_set_oom_error(parser);
            return false;
        }
    } else if (is_primitive_type_token(parser_current_token(parser)->type)) {
        ast_type_init_primitive(&parsed_type,
                                primitive_type_from_token(
                                    parser_current_token(parser)->type));
        parser_advance(parser);
    } else {
        parser_set_error(parser, *parser_current_token(parser), "Expected type.");
        return false;
    }

    /* Optional generic arguments. */
    if ((parsed_type.kind == AST_TYPE_NAMED || parsed_type.kind == AST_TYPE_ARR ||
         parsed_type.kind == AST_TYPE_PTR || parsed_type.kind == AST_TYPE_FUTURE ||
         parsed_type.kind == AST_TYPE_ATOMIC) &&
        parser_check(parser, TOK_LT)) {
        if (!parser_parse_generic_args(parser, &parsed_type)) {
            ast_type_free(&parsed_type);
            return false;
        }
    }

    if (!parse_array_dimensions(parser, &parsed_type)) {
        return false;
    }

    *type = parsed_type;
    return true;
}

bool parser_parse_generic_args(Parser *parser, AstType *type) {
    if (!parser_consume(parser, TOK_LT, "Expected '<'.")) {
        return false;
    }

    do {
        AstGenericArg arg;

        memset(&arg, 0, sizeof(arg));

        if (parser_match(parser, TOK_QUESTION)) {
            arg.kind = AST_GENERIC_ARG_WILDCARD;
            arg.type = NULL;
        } else {
            arg.type = malloc(sizeof(AstType));
            if (!arg.type) {
                parser_set_oom_error(parser);
                return false;
            }

            if (!parser_parse_type(parser, arg.type)) {
                free(arg.type);
                return false;
            }

            arg.kind = AST_GENERIC_ARG_TYPE;
        }

        if (!ast_type_add_generic_arg(type, &arg)) {
            if (arg.type) {
                ast_type_free(arg.type);
                free(arg.type);
            }
            parser_set_oom_error(parser);
            return false;
        }
    } while (parser_match(parser, TOK_COMMA));

    return parser_consume_gt(parser,
                             "Expected '>' to close generic arguments.");
}

bool parser_parse_parameter_list(Parser *parser, AstParameterList *list,
                                 bool allow_empty) {
    ast_parameter_list_init(list);

    if (parser_check(parser, TOK_RPAREN)) {
        if (allow_empty) {
            return true;
        }

        parser_set_error(parser, *parser_current_token(parser),
                         "Expected at least one parameter.");
        return false;
    }

    for (;;) {
        AstParameter parameter;
        const Token *name_token;

        memset(&parameter, 0, sizeof(parameter));
        if (parser_match(parser, TOK_PIPE) && parser_check(parser, TOK_VAR)) {
            parser_advance(parser); /* consume TOK_VAR */
            parameter.is_untyped = true;
            parameter.is_block = true;
        } else if (parser_match(parser, TOK_VAR)) {
            parameter.is_untyped = true;
        } else if (parser_check(parser, TOK_IDENTIFIER) &&
                   (parser_token_at(parser, parser->current + 1)->type == TOK_COMMA ||
                    parser_token_at(parser, parser->current + 1)->type == TOK_RPAREN ||
                    parser_token_at(parser, parser->current + 1)->type == TOK_ASSIGN)) {
            /* bare shorthand: untyped parameter with just a name, no type annotation */
            parameter.is_untyped = true;
        } else if (!parser_parse_type(parser, &parameter.type)) {
            ast_parameter_list_free(list);
            return false;
        }

        if (!parameter.is_untyped && parser_match(parser, TOK_ELLIPSIS)) {
            parameter.is_varargs = true;
        }

        name_token = parser_current_token(parser);
        parameter.name = parser_consume_identifier(parser, "Expected parameter name.");
        if (!parameter.name) {
            ast_type_free(&parameter.type);
            ast_parameter_list_free(list);
            return false;
        }
        parameter.name_span = parser_source_span(name_token);

        if (parser_match(parser, TOK_ASSIGN)) {
            parameter.default_expr = parse_expression_node(parser);
            if (!parameter.default_expr) {
                ast_type_free(&parameter.type);
                free(parameter.name);
                ast_parameter_list_free(list);
                return false;
            }
        }

        if (!parser_add_parameter(parser, list, &parameter)) {
            ast_parameter_list_free(list);
            return false;
        }

        if (parameter.is_varargs) {
            break;
        }

        if (!parser_match(parser, TOK_COMMA)) {
            break;
        }
    }

    return true;
}
