#include "ast_internal.h"

char *ast_copy_text(const char *text) {
    if (!text) {
        return NULL;
    }
    return ast_copy_text_n(text, strlen(text));
}

char *ast_copy_text_n(const char *text, size_t length) {
    char *copy;

    if (!text || length == SIZE_MAX) {
        return NULL;
    }

    copy = malloc(length + 1);
    if (!copy) {
        return NULL;
    }

    if (length > 0) {
        memcpy(copy, text, length);
    }
    copy[length] = '\0';
    return copy;
}

void ast_qualified_name_init(AstQualifiedName *name) {
    if (!name) {
        return;
    }
    memset(name, 0, sizeof(*name));
}

void ast_qualified_name_free(AstQualifiedName *name) {
    size_t i;

    if (!name) {
        return;
    }

    for (i = 0; i < name->count; i++) {
        free(name->segments[i]);
    }

    free(name->segments);
    memset(name, 0, sizeof(*name));
}

bool ast_qualified_name_append(AstQualifiedName *name, const char *segment) {
    char *copy;

    if (!name || !segment) {
        return false;
    }

    copy = ast_copy_text(segment);
    if (!copy) {
        return false;
    }

    if (!calynda_reserve_items((void **)&name->segments, &name->capacity,
                           name->count + 1, sizeof(*name->segments))) {
        free(copy);
        return false;
    }

    name->segments[name->count++] = copy;
    return true;
}

void ast_type_init_void(AstType *type) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_VOID;
}

void ast_type_init_primitive(AstType *type, AstPrimitiveType primitive) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_PRIMITIVE;
    type->primitive = primitive;
}

void ast_type_init_arr(AstType *type) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_ARR;
}

void ast_type_init_named(AstType *type, const char *name) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_NAMED;
    type->name = ast_copy_text(name);
}

void ast_type_init_thread(AstType *type) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_THREAD;
}

void ast_type_init_mutex(AstType *type) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_MUTEX;
}

void ast_type_init_future(AstType *type) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_FUTURE;
}

void ast_type_init_atomic(AstType *type) {
    if (!type) {
        return;
    }
    memset(type, 0, sizeof(*type));
    type->kind = AST_TYPE_ATOMIC;
}

void ast_type_free(AstType *type) {
    size_t i;

    if (!type) {
        return;
    }

    for (i = 0; i < type->dimension_count; i++) {
        free(type->dimensions[i].size_literal);
    }

    free(type->name);
    free(type->dimensions);
    ast_generic_arg_list_free(&type->generic_args);
    if (type->function_parameters) {
        ast_parameter_list_free(type->function_parameters);
        free(type->function_parameters);
    }
    if (type->function_return_type) {
        ast_type_free(type->function_return_type);
        free(type->function_return_type);
    }
    memset(type, 0, sizeof(*type));
}

bool ast_type_add_generic_arg(AstType *type, AstGenericArg *arg) {
    if (!type || !arg) {
        return false;
    }

    if (!calynda_reserve_items((void **)&type->generic_args.items,
                           &type->generic_args.capacity,
                           type->generic_args.count + 1,
                           sizeof(*type->generic_args.items))) {
        return false;
    }

    type->generic_args.items[type->generic_args.count++] = *arg;
    memset(arg, 0, sizeof(*arg));
    return true;
}

void ast_generic_arg_list_free(AstGenericArgList *list) {
    size_t i;

    if (!list) {
        return;
    }

    for (i = 0; i < list->count; i++) {
        if (list->items[i].type) {
            ast_type_free(list->items[i].type);
            free(list->items[i].type);
        }
    }

    free(list->items);
    memset(list, 0, sizeof(*list));
}

bool ast_type_add_dimension(AstType *type, bool has_size, const char *size_literal) {
    AstArrayDimension dimension;

    if (!type) {
        return false;
    }

    memset(&dimension, 0, sizeof(dimension));
    dimension.has_size = has_size;
    if (has_size) {
        if (!size_literal) {
            return false;
        }

        dimension.size_literal = ast_copy_text(size_literal);
        if (!dimension.size_literal) {
            return false;
        }
    }

    if (!calynda_reserve_items((void **)&type->dimensions, &type->dimension_capacity,
                           type->dimension_count + 1, sizeof(*type->dimensions))) {
        free(dimension.size_literal);
        return false;
    }

    type->dimensions[type->dimension_count++] = dimension;
    return true;
}

void ast_parameter_list_init(AstParameterList *list) {
    if (!list) {
        return;
    }
    memset(list, 0, sizeof(*list));
}

void ast_parameter_list_free(AstParameterList *list) {
    size_t i;

    if (!list) {
        return;
    }

    for (i = 0; i < list->count; i++) {
        ast_type_free(&list->items[i].type);
        free(list->items[i].name);
        ast_expression_free(list->items[i].default_expr);
    }

    free(list->items);
    memset(list, 0, sizeof(*list));
}

bool ast_parse_integer_literal(const char *text, unsigned long long *value_out) {
    unsigned long long value = 0;
    unsigned base = 10;
    bool has_digit = false;

    if (!text || !value_out) {
        return false;
    }
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text += 2;
    } else if (text[0] == '0' && (text[1] == 'b' || text[1] == 'B')) {
        base = 2;
        text += 2;
    } else if (text[0] == '0' && (text[1] == 'o' || text[1] == 'O')) {
        base = 8;
        text += 2;
    }
    for (; *text != '\0'; text++) {
        unsigned digit;

        if (*text == '_') {
            continue;
        }
        if (*text >= '0' && *text <= '9') {
            digit = (unsigned)(*text - '0');
        } else if (*text >= 'a' && *text <= 'f') {
            digit = (unsigned)(*text - 'a') + 10;
        } else if (*text >= 'A' && *text <= 'F') {
            digit = (unsigned)(*text - 'A') + 10;
        } else {
            return false;
        }
        if (digit >= base) {
            return false;
        }
        if (value > (~0ULL - digit) / base) {
            return false; /* does not fit in 64 bits */
        }
        value = value * base + digit;
        has_digit = true;
    }
    if (!has_digit) {
        return false;
    }
    *value_out = value;
    return true;
}

const char *ast_primitive_type_name(AstPrimitiveType primitive) {
    switch (primitive) {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) \
    case AST_PRIMITIVE_##id: return spelling;
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
    }
    return "unknown";
}

AstPrimitiveKind ast_primitive_kind(AstPrimitiveType primitive) {
    switch (primitive) {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) \
    case AST_PRIMITIVE_##id: return AST_PRIMITIVE_KIND_##kind;
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
    }
    return AST_PRIMITIVE_KIND_STRING;
}

int ast_primitive_value_bits(AstPrimitiveType primitive) {
    switch (primitive) {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) \
    case AST_PRIMITIVE_##id: return value_bits;
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
    }
    return 64;
}

size_t ast_primitive_memory_bytes(AstPrimitiveType primitive) {
    switch (primitive) {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) \
    case AST_PRIMITIVE_##id: return memory_bytes;
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
    }
    return 8;
}

bool ast_primitive_is_integer(AstPrimitiveType primitive) {
    AstPrimitiveKind kind = ast_primitive_kind(primitive);

    return kind == AST_PRIMITIVE_KIND_SIGNED || kind == AST_PRIMITIVE_KIND_UNSIGNED;
}

bool ast_primitive_is_float(AstPrimitiveType primitive) {
    return ast_primitive_kind(primitive) == AST_PRIMITIVE_KIND_FLOAT;
}

const char *ast_memory_op_name(AstMemoryOpKind kind) {
    switch (kind) {
#define CALYNDA_MEMORY_OP(name, id, arity, summary) case AST_MEMORY_##id: return name;
#include "../surface/builtins.def"
#undef CALYNDA_MEMORY_OP
    case AST_MEMORY_OP_COUNT:
        break;
    }
    return "unknown";
}

size_t ast_memory_op_arity(AstMemoryOpKind kind) {
    switch (kind) {
#define CALYNDA_MEMORY_OP(name, id, arity, summary) case AST_MEMORY_##id: return arity;
#include "../surface/builtins.def"
#undef CALYNDA_MEMORY_OP
    case AST_MEMORY_OP_COUNT:
        break;
    }
    return 0;
}

/* ---- Types as text ---------------------------------------------------- */

static bool ast_type_append_text(CalyndaText *text, const AstType *type,
                                 size_t consumed_dimensions);

static bool ast_function_type_append_text(CalyndaText *text, const AstType *type) {
    size_t i;

    if (!calynda_text_append_char(text, '(')) {
        return false;
    }
    for (i = 0; type->function_parameters && i < type->function_parameters->count; i++) {
        const AstParameter *parameter = &type->function_parameters->items[i];

        if (i > 0 && !calynda_text_append(text, ", ")) {
            return false;
        }
        if (parameter->is_untyped) {
            if (!calynda_text_append(text, "var")) {
                return false;
            }
        } else if (!ast_type_append_text(text, &parameter->type, 0) ||
                   (parameter->is_varargs && !calynda_text_append(text, "..."))) {
            return false;
        }
    }
    return calynda_text_append(text, ") -> ") &&
           ast_type_append_text(text, type->function_return_type, 0);
}

static bool ast_type_append_text(CalyndaText *text, const AstType *type,
                                 size_t consumed_dimensions) {
    const char *name = "?";
    size_t i;

    if (!type) {
        return calynda_text_append(text, "?");
    }
    if (type->kind == AST_TYPE_FUNCTION) {
        /* An array of functions needs the parentheses back. */
        bool is_array = type->dimension_count > consumed_dimensions;

        if ((is_array && !calynda_text_append_char(text, '(')) ||
            !ast_function_type_append_text(text, type) ||
            (is_array && !calynda_text_append_char(text, ')'))) {
            return false;
        }
    } else {
        switch (type->kind) {
        case AST_TYPE_VOID:      name = "void"; break;
        case AST_TYPE_PRIMITIVE: name = ast_primitive_type_name(type->primitive); break;
        case AST_TYPE_ARR:       name = "arr"; break;
        case AST_TYPE_PTR:       name = "ptr"; break;
        case AST_TYPE_NAMED:     name = type->name ? type->name : "?"; break;
        case AST_TYPE_THREAD:    name = "Thread"; break;
        case AST_TYPE_MUTEX:     name = "Mutex"; break;
        case AST_TYPE_FUTURE:    name = "Future"; break;
        case AST_TYPE_ATOMIC:    name = "Atomic"; break;
        case AST_TYPE_FUNCTION:  break;
        }
        if (!calynda_text_append(text, name)) {
            return false;
        }
        if (type->generic_args.count > 0) {
            if (!calynda_text_append_char(text, '<')) {
                return false;
            }
            for (i = 0; i < type->generic_args.count; i++) {
                if (i > 0 && !calynda_text_append(text, ", ")) {
                    return false;
                }
                if (type->generic_args.items[i].kind == AST_GENERIC_ARG_WILDCARD
                        ? !calynda_text_append_char(text, '?')
                        : !ast_type_append_text(text, type->generic_args.items[i].type, 0)) {
                    return false;
                }
            }
            if (!calynda_text_append_char(text, '>')) {
                return false;
            }
        }
    }
    for (i = consumed_dimensions; i < type->dimension_count; i++) {
        if (type->dimensions[i].has_size && type->dimensions[i].size_literal
                ? !calynda_text_appendf(text, "[%s]", type->dimensions[i].size_literal)
                : !calynda_text_append(text, "[]")) {
            return false;
        }
    }
    return true;
}

char *ast_type_slice_to_string(const AstType *type, size_t consumed_dimensions) {
    CalyndaText text;

    memset(&text, 0, sizeof(text));
    if (!ast_type_append_text(&text, type, consumed_dimensions)) {
        free(text.data);
        return NULL;
    }
    return text.data ? text.data : ast_copy_text("");
}

char *ast_type_to_string(const AstType *type) {
    return ast_type_slice_to_string(type, 0);
}

const AstExpression *ast_cleanup_free_argument(const AstExpression *memory_operation) {
    const AstExpression *argument;

    if (!memory_operation || memory_operation->kind != AST_EXPR_MEMORY_OP ||
        memory_operation->as.memory_op.kind != AST_MEMORY_CLEANUP ||
        memory_operation->as.memory_op.arguments.count != 2) {
        return NULL;
    }
    argument = memory_operation->as.memory_op.arguments.items[1];
    while (argument && argument->kind == AST_EXPR_GROUPING) {
        argument = argument->as.grouping.inner;
    }
    return argument && argument->kind == AST_EXPR_IDENTIFIER &&
           argument->as.identifier && strcmp(argument->as.identifier, "free") == 0
        ? argument
        : NULL;
}
