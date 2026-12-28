#ifndef CALYNDA_TYPE_RESOLUTION_H
#define CALYNDA_TYPE_RESOLUTION_H

#include "ast.h"

#include <stdbool.h>
#include <stddef.h>
#include "diagnostic.h"

typedef enum {
    RESOLVED_TYPE_INVALID = 0,
    RESOLVED_TYPE_VOID,
    RESOLVED_TYPE_VALUE,
    RESOLVED_TYPE_NAMED,
    RESOLVED_TYPE_FUNCTION
} ResolvedTypeKind;

typedef struct {
    bool               has_size;
    unsigned long long size;
} ArrayExtent;

typedef struct {
    ResolvedTypeKind kind;
    AstPrimitiveType primitive;
    size_t           array_depth;
    const ArrayExtent *array_extents;
    const char      *name;             /* for RESOLVED_TYPE_NAMED */
    size_t           generic_arg_count; /* for RESOLVED_TYPE_NAMED */
    const AstType   *function_type;     /* for RESOLVED_TYPE_FUNCTION: its parameters and return type */
} ResolvedType;

typedef struct {
    const AstType *type_ref;
    ResolvedType   type;
} ResolvedTypeEntry;

typedef struct {
    const AstExpression *cast_expression;
    ResolvedType         target_type;
} ResolvedCastTypeEntry;

typedef CalyndaDiagnostic TypeResolutionError;

typedef struct {
    const char               *name;
    const AstTypeAliasDecl   *decl;
} TypeAliasEntry;

typedef struct {
    const AstProgram      *program;
    ResolvedTypeEntry     *type_entries;
    size_t                 type_count;
    size_t                 type_capacity;
    ResolvedCastTypeEntry *cast_entries;
    size_t                 cast_count;
    size_t                 cast_capacity;
    TypeAliasEntry        *alias_entries;
    size_t                 alias_count;
    size_t                 alias_capacity;
    ArrayExtent          **owned_array_extent_blocks;
    size_t                 owned_array_extent_block_count;
    size_t                 owned_array_extent_block_capacity;
    TypeResolutionError    error;
    bool                   has_error;
} TypeResolver;

void type_resolver_init(TypeResolver *resolver);
void type_resolver_free(TypeResolver *resolver);
bool type_resolver_resolve_program(TypeResolver *resolver, const AstProgram *program);

const TypeResolutionError *type_resolver_get_error(const TypeResolver *resolver);
bool type_resolver_format_error(const TypeResolutionError *error,
                                char *buffer,
                                size_t buffer_size);

const ResolvedType *type_resolver_get_type(const TypeResolver *resolver,
                                           const AstType *type_ref);
const ResolvedType *type_resolver_get_cast_target_type(const TypeResolver *resolver,
                                                       const AstExpression *cast_expression);
bool resolved_type_to_string(ResolvedType type, char *buffer, size_t buffer_size);

#endif /* CALYNDA_TYPE_RESOLUTION_H */
