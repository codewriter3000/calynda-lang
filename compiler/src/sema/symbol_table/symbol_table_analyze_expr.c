#include "symbol_table.h"
#include "../../surface/builtins.h"
#include "symbol_table_internal.h"

#include <stdlib.h>
#include <string.h>

/* The import declaration behind `symbol`, when it names a package that is
 * compiled into this program (see AstImportDecl.is_merged_package). */
static const AstImportDecl *st_merged_package_import(const Symbol *symbol) {
    const AstImportDecl *import_decl;

    if (!symbol || symbol->kind != SYMBOL_KIND_IMPORT || !symbol->declaration) {
        return NULL;
    }
    import_decl = symbol->declaration;
    return import_decl->is_merged_package ? import_decl : NULL;
}

/*
 * `package.member`, where the package is compiled into this program, is the
 * top-level declaration `member` of that package. The expression is turned
 * into a plain reference to that declaration here, once, so every later
 * stage treats `utils.twice(21)` exactly as it treats `twice(21)`. The
 * reference is bound to the top-level symbol directly: a local variable
 * that happens to be called `twice` does not get in the way.
 */
static bool st_resolve_package_member(SymbolTable *table,
                                      const AstExpression *expression,
                                      const Symbol *package_symbol,
                                      const AstImportDecl *import_decl,
                                      Scope *scope) {
    AstExpression *mutable_expression = (AstExpression *)expression;
    const char *member = expression->as.member.member;
    const OverloadSet *overload_set;
    const Symbol *resolved;
    bool exported = false;
    char *name;
    size_t i;

    for (i = 0; member && i < import_decl->package_export_count; i++) {
        if (strcmp(import_decl->package_exports[i], member) == 0) {
            exported = true;
            break;
        }
    }
    overload_set = exported
        ? scope_lookup_local_overload_set(table->root_scope, member) : NULL;
    resolved = exported ? scope_lookup_local(table->root_scope, member) : NULL;
    if (!overload_set && !resolved) {
        st_set_error_at(table,
                        expression->source_span,
                        &package_symbol->declaration_span,
                        "Package '%s' does not export '%s'.",
                        package_symbol->qualified_name ? package_symbol->qualified_name
                                                       : package_symbol->name,
                        member ? member : "?");
        return false;
    }

    name = mutable_expression->as.member.member;
    ast_expression_free(mutable_expression->as.member.target);
    memset(&mutable_expression->as, 0, sizeof(mutable_expression->as));
    mutable_expression->kind = AST_EXPR_IDENTIFIER;
    mutable_expression->as.identifier = name;
    return st_resolutions_append(table, expression, scope,
                                 overload_set ? NULL : resolved, overload_set);
}

bool st_analyze_expression(SymbolTable *table, const AstExpression *expression,
                           Scope *scope) {
    size_t i;

    if (!expression) {
        return true;
    }

    switch (expression->kind) {
    case AST_EXPR_LITERAL:
        if (expression->as.literal.kind == AST_LITERAL_TEMPLATE) {
            for (i = 0; i < expression->as.literal.as.template_parts.count; i++) {
                const AstTemplatePart *part =
                    &expression->as.literal.as.template_parts.items[i];

                if (part->kind == AST_TEMPLATE_PART_EXPRESSION &&
                    !st_analyze_expression(table, part->as.expression, scope)) {
                    return false;
                }
            }
        }
        return true;

    case AST_EXPR_IDENTIFIER:
        {
            const OverloadSet *resolved_overload_set =
                symbol_table_lookup_overload_set(table, scope, expression->as.identifier);
            const Symbol *resolved = symbol_table_lookup(table, scope,
                                                         expression->as.identifier);

            if (resolved_overload_set) {
                return st_resolutions_append(table,
                                             expression,
                                             scope,
                                             NULL,
                                             resolved_overload_set);
            }

            if (st_merged_package_import(resolved)) {
                st_set_error_at(table,
                                expression->source_span,
                                &resolved->declaration_span,
                                "Package '%s' is not a value. Use one of its members, as in %s.name.",
                                resolved->qualified_name ? resolved->qualified_name
                                                         : resolved->name,
                                expression->as.identifier);
                return false;
            }

            if (resolved) {
                return st_resolutions_append(table, expression, scope, resolved, NULL);
            }

            /* A name the language predeclares (see surface/builtins.def). */
            if (calynda_builtin_function(expression->as.identifier) ||
                calynda_builtin_is_type(expression->as.identifier)) {
                return true;
            }

            return st_unresolved_append(table, expression, scope);
        }

    case AST_EXPR_LAMBDA:
        return st_analyze_lambda_expression(table, expression, scope);

    case AST_EXPR_ASSIGNMENT:
        return st_analyze_expression(table, expression->as.assignment.target, scope) &&
               st_analyze_expression(table, expression->as.assignment.value, scope);

    case AST_EXPR_TERNARY:
        return st_analyze_expression(table, expression->as.ternary.condition, scope) &&
               st_analyze_expression(table, expression->as.ternary.then_branch, scope) &&
               st_analyze_expression(table, expression->as.ternary.else_branch, scope);

    case AST_EXPR_BINARY:
        return st_analyze_expression(table, expression->as.binary.left, scope) &&
               st_analyze_expression(table, expression->as.binary.right, scope);

    case AST_EXPR_UNARY:
        return st_analyze_expression(table, expression->as.unary.operand, scope);

    case AST_EXPR_CALL:
        if (!st_analyze_expression(table, expression->as.call.callee, scope)) {
            return false;
        }
        for (i = 0; i < expression->as.call.arguments.count; i++) {
            if (!st_analyze_expression(table, expression->as.call.arguments.items[i], scope)) {
                return false;
            }
        }
        return true;

    case AST_EXPR_INDEX:
        return st_analyze_expression(table, expression->as.index.target, scope) &&
               st_analyze_expression(table, expression->as.index.index, scope);

    case AST_EXPR_MEMBER:
        if (expression->as.member.target &&
            expression->as.member.target->kind == AST_EXPR_IDENTIFIER) {
            const Symbol *target = symbol_table_lookup(
                table, scope, expression->as.member.target->as.identifier);
            const AstImportDecl *import_decl = st_merged_package_import(target);

            if (import_decl) {
                return st_resolve_package_member(table, expression, target,
                                                 import_decl, scope);
            }
        }
        return st_analyze_expression(table, expression->as.member.target, scope);

    case AST_EXPR_CAST:
        return st_analyze_expression(table, expression->as.cast.expression, scope);

    case AST_EXPR_ARRAY_LITERAL:
        for (i = 0; i < expression->as.array_literal.elements.count; i++) {
            if (!st_analyze_expression(table,
                                       expression->as.array_literal.elements.items[i],
                                       scope)) {
                return false;
            }
        }
        return true;

    case AST_EXPR_GROUPING:
        return st_analyze_expression(table, expression->as.grouping.inner, scope);

    case AST_EXPR_DISCARD:
        return true;

    case AST_EXPR_POST_INCREMENT:
        return st_analyze_expression(table, expression->as.post_increment.operand, scope);

    case AST_EXPR_POST_DECREMENT:
        return st_analyze_expression(table, expression->as.post_decrement.operand, scope);

    case AST_EXPR_MEMORY_OP:
        {
            const char *op_name = ast_memory_op_name(expression->as.memory_op.kind);
            const Symbol *declared = st_lookup_in_scopes(scope, op_name);

            if (declared) {
                st_set_error_at(table,
                                expression->source_span,
                                &declared->declaration_span,
                                "'%s(...)' is the builtin memory operation, but '%s' is also declared in this program. Rename the declaration to call it.",
                                op_name,
                                op_name);
                return false;
            }
        }
        for (i = 0; i < expression->as.memory_op.arguments.count; i++) {
            /* cleanup(pointer, free): free is the built-in, as it is in
             * free(pointer). */
            if (i == 1 && ast_cleanup_free_argument(expression)) {
                const Symbol *declared_free = st_lookup_in_scopes(scope, "free");

                if (declared_free) {
                    st_set_error_at(table,
                                    ast_cleanup_free_argument(expression)->source_span,
                                    &declared_free->declaration_span,
                                    "'free' in cleanup(...) is the builtin memory operation, but 'free' is also declared in this program. Rename the declaration to pass it.");
                    return false;
                }
                continue;
            }
            if (!st_analyze_expression(table,
                                       expression->as.memory_op.arguments.items[i],
                                       scope)) {
                return false;
            }
        }
        return true;
    case AST_EXPR_SPAWN:
        return st_analyze_expression(table, expression->as.spawn.callable, scope);

    case AST_EXPR_NONLOCAL_RETURN:
        if (expression->as.nonlocal_return_value) {
            return st_analyze_expression(table, expression->as.nonlocal_return_value, scope);
        }
        return true;
    }

    return false;
}

bool st_add_parameter_symbols(SymbolTable *table,
                              const AstParameterList *parameters,
                              Scope *scope) {
    size_t i;

    for (i = 0; i < parameters->count; i++) {
        const AstParameter *parameter = &parameters->items[i];
        const Symbol *conflicting_symbol = scope_lookup_local(scope, parameter->name);
        Symbol *symbol;

        if (conflicting_symbol) {
            st_set_error_at(table,
                            parameter->name_span,
                            &conflicting_symbol->declaration_span,
                            "Duplicate symbol '%s' in %s.",
                            parameter->name,
                            scope_kind_name(scope->kind));
            return false;
        }

        symbol = st_symbol_new(table, SYMBOL_KIND_PARAMETER,
                               parameter->name, NULL,
                               parameter->is_untyped ? NULL : &parameter->type,
                               false, false,
                               false, false, false, false,
                               parameter->name_span,
                               parameter, scope);
        if (!symbol) {
            return false;
        }
        symbol->is_untyped = parameter->is_untyped;
        symbol->is_block   = parameter->is_block;
        symbol->is_varargs = parameter->is_varargs;

        if (!st_scope_append_symbol(table, scope, symbol)) {
            st_symbol_free(symbol);
            return false;
        }
    }

    return true;
}

bool st_add_local_symbol(SymbolTable *table,
                         const AstLocalBindingStatement *binding,
                         Scope *scope) {
    const Symbol *conflicting_symbol = scope_lookup_local(scope, binding->name);
    Symbol *symbol;

    if (conflicting_symbol) {
        st_set_error_at(table,
                        binding->name_span,
                        &conflicting_symbol->declaration_span,
                        "Duplicate symbol '%s' in %s.",
                        binding->name,
                        scope_kind_name(scope->kind));
        return false;
    }

    symbol = st_symbol_new(table, SYMBOL_KIND_LOCAL,
                           binding->name, NULL,
                           &binding->declared_type,
                           binding->is_inferred_type,
                           binding->is_final,
                           false, false,
                           binding->is_internal, false,
                           binding->name_span,
                           binding, scope);
    if (!symbol) {
        return false;
    }

    if (!st_scope_append_symbol(table, scope, symbol)) {
        st_symbol_free(symbol);
        return false;
    }

    return true;
}
