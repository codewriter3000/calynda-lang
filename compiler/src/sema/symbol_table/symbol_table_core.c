#include "symbol_table.h"
#include "symbol_table_internal.h"

#include <stdlib.h>
#include <string.h>

void st_symbol_free(Symbol *symbol) {
    if (!symbol) {
        return;
    }

    free(symbol->name);
    free(symbol->qualified_name);
    if (symbol->has_external_declared_type) {
        ast_type_free(&symbol->external_declared_type);
    }
    if (symbol->has_external_return_type) {
        ast_type_free(&symbol->external_return_type);
    }
    ast_parameter_list_free(&symbol->external_parameters);
    free(symbol);
}

void st_overload_set_free(OverloadSet *overload_set) {
    if (!overload_set) {
        return;
    }

    free(overload_set->name);
    free(overload_set->symbols);
    free(overload_set);
}

void st_scope_free(Scope *scope) {
    size_t i;

    if (!scope) {
        return;
    }

    for (i = 0; i < scope->child_count; i++) {
        st_scope_free(scope->children[i]);
    }

    for (i = 0; i < scope->symbol_count; i++) {
        st_symbol_free(scope->symbols[i]);
    }
    for (i = 0; i < scope->overload_set_count; i++) {
        st_overload_set_free(scope->overload_sets[i]);
    }

    free(scope->children);
    free(scope->symbols);
    free(scope->overload_sets);
    free(scope);
}

Scope *st_scope_new(SymbolTable *table, ScopeKind kind,
                    const void *owner, Scope *parent) {
    Scope *scope = calloc(1, sizeof(*scope));

    if (!scope) {
        st_set_error(table, "Out of memory while creating a scope.");
        return NULL;
    }

    scope->kind = kind;
    scope->owner = owner;
    scope->parent = parent;

    if (parent && !st_append_scope_child(table, parent, scope)) {
        free(scope);
        return NULL;
    }

    return scope;
}

bool st_append_scope_child(SymbolTable *table, Scope *parent, Scope *child) {
    Scope **resized;
    size_t new_capacity;

    if (parent->child_count < parent->child_capacity) {
        parent->children[parent->child_count++] = child;
        return true;
    }

    new_capacity = (parent->child_capacity == 0) ? 4 : parent->child_capacity * 2;
    resized = realloc(parent->children, new_capacity * sizeof(*parent->children));
    if (!resized) {
        st_set_error(table, "Out of memory while growing child scopes.");
        return false;
    }

    parent->children = resized;
    parent->child_capacity = new_capacity;
    parent->children[parent->child_count++] = child;
    return true;
}

char *st_qualified_name_to_string(const AstQualifiedName *name) {
    size_t i;
    size_t length = 0;
    char *buffer;
    char *cursor;

    if (!name || name->count == 0) {
        return ast_copy_text("");
    }

    for (i = 0; i < name->count; i++) {
        length += strlen(name->segments[i]);
        if (i + 1 < name->count) {
            length++;
        }
    }

    buffer = malloc(length + 1);
    if (!buffer) {
        return NULL;
    }

    cursor = buffer;
    for (i = 0; i < name->count; i++) {
        size_t segment_length = strlen(name->segments[i]);

        memcpy(cursor, name->segments[i], segment_length);
        cursor += segment_length;

        if (i + 1 < name->count) {
            *cursor++ = '.';
        }
    }

    *cursor = '\0';
    return buffer;
}

char *st_qualified_name_tail(const AstQualifiedName *name) {
    if (!name || name->count == 0) {
        return ast_copy_text("");
    }

    return ast_copy_text(name->segments[name->count - 1]);
}

Symbol *st_symbol_new(SymbolTable *table, SymbolKind kind,
                      const char *name, const char *qualified_name,
                      const AstType *declared_type,
                      bool is_inferred_type, bool is_final,
                      bool is_exported, bool is_static,
                      bool is_internal, bool is_thread_local,
                      AstSourceSpan declaration_span,
                      const void *declaration, Scope *scope) {
    Symbol *symbol;

    /* The runtime's own functions are named __calynda_...; a program's
     * declaration with such a name would be mistaken for one of them. */
    if (name && strncmp(name, "__calynda_", 10) == 0) {
        st_set_error_at(table, declaration_span, NULL,
                        "'%s' cannot be declared: names beginning with '__calynda_' are reserved for the runtime.",
                        name);
        return NULL;
    }

    symbol = calloc(1, sizeof(*symbol));
    if (!symbol) {
        st_set_error(table, "Out of memory while creating a symbol.");
        return NULL;
    }

    symbol->kind = kind;
    symbol->declared_type = declared_type;
    symbol->is_inferred_type = is_inferred_type;
    symbol->is_final = is_final;
    symbol->is_exported = is_exported;
    symbol->is_static = is_static;
    symbol->is_internal = is_internal;
    symbol->is_thread_local = is_thread_local;
    symbol->declaration_span = declaration_span;
    symbol->declaration = declaration;
    symbol->scope = scope;

    if (name) {
        symbol->name = ast_copy_text(name);
        if (!symbol->name) {
            st_set_error(table, "Out of memory while copying a symbol name.");
            st_symbol_free(symbol);
            return NULL;
        }
    }

    if (qualified_name) {
        symbol->qualified_name = ast_copy_text(qualified_name);
        if (!symbol->qualified_name) {
            st_set_error(table,
                         "Out of memory while copying a qualified symbol name.");
            st_symbol_free(symbol);
            return NULL;
        }
    }

    return symbol;
}

OverloadSet *st_overload_set_new(SymbolTable *table,
                                 const char *name,
                                 Scope *scope,
                                 AstSourceSpan declaration_span) {
    OverloadSet *overload_set = calloc(1, sizeof(*overload_set));

    if (!overload_set) {
        st_set_error(table, "Out of memory while creating an overload set.");
        return NULL;
    }

    overload_set->scope = scope;
    overload_set->declaration_span = declaration_span;
    overload_set->name = ast_copy_text(name);
    if (name && !overload_set->name) {
        st_set_error(table, "Out of memory while copying an overload-set name.");
        st_overload_set_free(overload_set);
        return NULL;
    }

    return overload_set;
}

bool st_scope_append_symbol(SymbolTable *table, Scope *scope, Symbol *symbol) {
    Symbol **resized;
    size_t new_capacity;

    if (scope->symbol_count < scope->symbol_capacity) {
        scope->symbols[scope->symbol_count++] = symbol;
        return true;
    }

    new_capacity = (scope->symbol_capacity == 0) ? 4 : scope->symbol_capacity * 2;
    resized = realloc(scope->symbols, new_capacity * sizeof(*scope->symbols));
    if (!resized) {
        st_set_error(table, "Out of memory while growing scope symbols.");
        return false;
    }

    scope->symbols = resized;
    scope->symbol_capacity = new_capacity;
    scope->symbols[scope->symbol_count++] = symbol;
    return true;
}

bool st_scope_append_overload_set(SymbolTable *table,
                                  Scope *scope,
                                  OverloadSet *overload_set) {
    OverloadSet **resized;
    size_t new_capacity;

    if (scope->overload_set_count < scope->overload_set_capacity) {
        scope->overload_sets[scope->overload_set_count++] = overload_set;
        return true;
    }

    new_capacity = (scope->overload_set_capacity == 0)
        ? 4
        : scope->overload_set_capacity * 2;
    resized = realloc(scope->overload_sets, new_capacity * sizeof(*scope->overload_sets));
    if (!resized) {
        st_set_error(table, "Out of memory while growing scope overload sets.");
        return false;
    }

    scope->overload_sets = resized;
    scope->overload_set_capacity = new_capacity;
    scope->overload_sets[scope->overload_set_count++] = overload_set;
    return true;
}

bool st_overload_set_append_symbol(SymbolTable *table,
                                   OverloadSet *overload_set,
                                   Symbol *symbol) {
    Symbol **resized;
    size_t new_capacity;

    if (!overload_set || !symbol) {
        return false;
    }

    if (overload_set->symbol_count < overload_set->symbol_capacity) {
        overload_set->symbols[overload_set->symbol_count++] = symbol;
        return true;
    }

    new_capacity = (overload_set->symbol_capacity == 0)
        ? 4
        : overload_set->symbol_capacity * 2;
    resized = realloc(overload_set->symbols, new_capacity * sizeof(*overload_set->symbols));
    if (!resized) {
        st_set_error(table, "Out of memory while growing overload-set members.");
        return false;
    }

    overload_set->symbols = resized;
    overload_set->symbol_capacity = new_capacity;
    overload_set->symbols[overload_set->symbol_count++] = symbol;
    return true;
}
