#ifndef HIR_INTERNAL_H
#define HIR_INTERNAL_H

#include "hir.h"
#include "support.h"

/*
 * The type checker gives a function value its function type. HIR describes
 * the same value by what it returns, together with is_callable and a
 * signature, and everything after HIR is written against that form.
 */
static inline CheckedType hr_info_type(const TypeCheckInfo *info) {
    if (info->is_callable && info->type.kind == CHECKED_TYPE_FUNCTION &&
        info->type.array_depth == 0) {
        return info->callable_return_type;
    }
    return info->type;
}

typedef struct {
    HirProgram         *program;
    const AstProgram   *ast_program;
    const SymbolTable  *symbols;
    const TypeChecker  *checker;
    bool                current_boot_context;
    bool                current_manual_context;
    bool                current_size_focus;
    const AstParameterList *inline_parameters;
    const Symbol      **inline_parameter_symbols;
    const AstExpression *const *inline_argument_sources;
    size_t              inline_resolved_count;
    size_t              synthetic_local_count;
} HirBuildContext;

/* hir_memory.c */
void hr_free_named_symbol(HirNamedSymbol *symbol);
void hr_free_callable_signature(HirCallableSignature *signature);
void hr_free_parameter_list(HirParameterList *list);
void hr_free_template_part_list(HirTemplatePartList *list);
void hr_free_call_expression(HirCallExpression *call);
void hr_free_array_literal_expression(HirArrayLiteralExpression *array_literal);

/* hir_helpers.c */
bool hr_source_span_is_valid(AstSourceSpan span);
size_t hr_primitive_byte_size(AstPrimitiveType primitive);
size_t hr_layout_byte_size(const SymbolTable *symbols, const char *name);
void hr_set_error(HirBuildContext *context,
                  AstSourceSpan primary_span,
                  const AstSourceSpan *related_span,
                  const char *format,
                  ...);
char *hr_qualified_name_to_string(const AstQualifiedName *name);
bool hr_append_named_symbol(HirNamedSymbol **items, size_t *count,
                            size_t *capacity, HirNamedSymbol symbol);
bool hr_append_top_level_decl(HirProgram *program, HirTopLevelDecl *decl);
bool hr_append_parameter(HirParameterList *list, HirParameter parameter);
bool hr_append_template_part(HirTemplatePartList *list, HirTemplatePart part);
bool hr_append_argument(HirCallExpression *call, HirExpression *argument);
bool hr_append_array_element(HirArrayLiteralExpression *array_literal,
                             HirExpression *element);
bool hr_append_statement(HirBlock *block, HirStatement *statement);
CheckedType hr_checked_type_from_resolved_type(ResolvedType type);
CheckedType hr_checked_type_void_value(void);
HirBlock *hr_block_new(void);
HirStatement *hr_statement_new(HirStatementKind kind);
HirExpression *hr_expression_new(HirExpressionKind kind);
HirTopLevelDecl *hr_top_level_decl_new(HirTopLevelDeclKind kind);

/* hir_lower.c */
bool hr_lower_callable_signature(HirBuildContext *context,
                                 const TypeCheckInfo *info,
                                 HirCallableSignature *signature);
bool hr_lower_parameters(HirBuildContext *context,
                         HirParameterList *out,
                         const AstParameterList *parameters,
                         const Scope *scope);
HirBlock *hr_lower_body_to_block(HirBuildContext *context,
                                 const AstLambdaBody *body);
HirBlock *hr_lower_start_body_to_block(HirBuildContext *context,
                                       const AstLambdaBody *body);
HirBlock *hr_lower_block(HirBuildContext *context, const AstBlock *block);

/* hir_lower_stmt.c */
HirStatement *hr_lower_statement(HirBuildContext *context,
                                 const AstStatement *statement,
                                 const Scope *scope);
bool hr_lower_swap_statement(HirBuildContext *context,
                             HirBlock *block,
                             const AstStatement *statement);
bool hr_lower_inline_asm_statement(HirBuildContext *context,
                                   HirBlock *block,
                                   const AstStatement *statement);

/* hir_lower_expr.c */
HirExpression *hr_lower_expression(HirBuildContext *context,
                                   const AstExpression *expression);
HirExpression *hr_make_default_initializer_expression(HirBuildContext *context,
                                                      CheckedType type,
                                                      AstSourceSpan source_span);
HirExpression *hr_lower_memory_expression(HirBuildContext *context,
                                          const AstExpression *expression,
                                          const TypeCheckInfo *info);
HirExpression *hr_lower_mmio_value_expression(HirBuildContext *context,
                                              const AstExpression *expression,
                                              const TypeCheckInfo *info);

/* hir_lower_expr_ext.c */
HirExpression *hr_lower_expr_complex(HirBuildContext *context,
                                     const AstExpression *expression,
                                     HirExpression *hir_expression,
                                     const TypeCheckInfo *info);

/* hir_lower_decls.c */
bool hr_lower_top_level_decls(HirBuildContext *context);

#endif
