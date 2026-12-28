#include "hir_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool hr_source_span_is_valid(AstSourceSpan span) {
    return span.start_line > 0 && span.start_column > 0;
}

void hr_set_error(HirBuildContext *context,
                  AstSourceSpan primary_span,
                  const AstSourceSpan *related_span,
                  const char *format,
                  ...) {
    va_list args;

    if (!context || !context->program || context->program->has_error) {
        return;
    }

    context->program->has_error = true;
    context->program->error.primary_span = primary_span;
    if (related_span && hr_source_span_is_valid(*related_span)) {
        context->program->error.related_span = *related_span;
        context->program->error.has_related_span = true;
    }

    va_start(args, format);
    vsnprintf(context->program->error.message,
              sizeof(context->program->error.message),
              format,
              args);
    va_end(args);
}

char *hr_qualified_name_to_string(const AstQualifiedName *name) {
    size_t i;
    size_t length = 0;
    char *joined;
    char *cursor;

    if (!name || name->count == 0) {
        return ast_copy_text("");
    }

    for (i = 0; i < name->count; i++) {
        length += strlen(name->segments[i]);
        if (i + 1 < name->count) {
            length += 1;
        }
    }

    joined = malloc(length + 1);
    if (!joined) {
        return NULL;
    }

    cursor = joined;
    for (i = 0; i < name->count; i++) {
        size_t segment_length = strlen(name->segments[i]);

        memcpy(cursor, name->segments[i], segment_length);
        cursor += segment_length;
        if (i + 1 < name->count) {
            *cursor++ = '.';
        }
    }
    *cursor = '\0';
    return joined;
}

bool hr_append_named_symbol(HirNamedSymbol **items,
                            size_t *count,
                            size_t *capacity,
                            HirNamedSymbol symbol) {
    if (!calynda_reserve_items((void **)items, capacity, *count + 1, sizeof(**items))) {
        return false;
    }

    (*items)[(*count)++] = symbol;
    return true;
}

bool hr_append_top_level_decl(HirProgram *program, HirTopLevelDecl *decl) {
    if (!calynda_reserve_items((void **)&program->top_level_decls,
                          &program->top_level_capacity,
                          program->top_level_count + 1,
                          sizeof(*program->top_level_decls))) {
        return false;
    }

    program->top_level_decls[program->top_level_count++] = decl;
    return true;
}

bool hr_append_parameter(HirParameterList *list, HirParameter parameter) {
    if (!calynda_reserve_items((void **)&list->items,
                          &list->capacity,
                          list->count + 1,
                          sizeof(*list->items))) {
        return false;
    }

    list->items[list->count++] = parameter;
    return true;
}

bool hr_append_template_part(HirTemplatePartList *list, HirTemplatePart part) {
    if (!calynda_reserve_items((void **)&list->items,
                          &list->capacity,
                          list->count + 1,
                          sizeof(*list->items))) {
        return false;
    }

    list->items[list->count++] = part;
    return true;
}

bool hr_append_argument(HirCallExpression *call, HirExpression *argument) {
    if (!calynda_reserve_items((void **)&call->arguments,
                          &call->argument_capacity,
                          call->argument_count + 1,
                          sizeof(*call->arguments))) {
        return false;
    }

    call->arguments[call->argument_count++] = argument;
    return true;
}

bool hr_append_array_element(HirArrayLiteralExpression *array_literal,
                             HirExpression *element) {
    if (!calynda_reserve_items((void **)&array_literal->elements,
                          &array_literal->element_capacity,
                          array_literal->element_count + 1,
                          sizeof(*array_literal->elements))) {
        return false;
    }

    array_literal->elements[array_literal->element_count++] = element;
    return true;
}

bool hr_append_statement(HirBlock *block, HirStatement *statement) {
    if (!calynda_reserve_items((void **)&block->statements,
                          &block->statement_capacity,
                          block->statement_count + 1,
                          sizeof(*block->statements))) {
        return false;
    }

    block->statements[block->statement_count++] = statement;
    return true;
}

CheckedType hr_checked_type_from_resolved_type(ResolvedType type) {
    CheckedType checked;

    memset(&checked, 0, sizeof(checked));
    switch (type.kind) {
    case RESOLVED_TYPE_VOID:
        checked.kind = CHECKED_TYPE_VOID;
        break;
    case RESOLVED_TYPE_VALUE:
        checked.kind = CHECKED_TYPE_VALUE;
        checked.primitive = type.primitive;
        checked.array_depth = type.array_depth;
        checked.array_extents = type.array_extents;
        break;
    case RESOLVED_TYPE_INVALID:
    default:
        checked.kind = CHECKED_TYPE_INVALID;
        break;
    }

    return checked;
}

size_t hr_primitive_byte_size(AstPrimitiveType primitive) {
    return ast_primitive_memory_bytes(primitive);
}

CheckedType hr_checked_type_void_value(void) {
    CheckedType type;

    memset(&type, 0, sizeof(type));
    type.kind = CHECKED_TYPE_VOID;
    return type;
}

size_t hr_layout_byte_size(const SymbolTable *symbols, const char *name) {
    const Scope *root;
    const Symbol *sym;
    const AstLayoutDecl *layout;
    size_t total = 0;
    size_t i;

    if (!symbols || !name) {
        return 0;
    }
    root = symbol_table_root_scope(symbols);
    sym = scope_lookup_local(root, name);
    if (!sym || sym->kind != SYMBOL_KIND_LAYOUT || !sym->declaration) {
        return 0;
    }
    layout = (const AstLayoutDecl *)sym->declaration;
    for (i = 0; i < layout->field_count; i++) {
        const AstType *ft = &layout->fields[i].field_type;
        if (ft->kind == AST_TYPE_PRIMITIVE) {
            total += hr_primitive_byte_size(ft->primitive);
        } else {
            total += 8; /* fallback word size for non-primitive field types */
        }
    }
    return total;
}
