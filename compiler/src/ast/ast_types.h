#ifndef CALYNDA_AST_TYPES_H
#define CALYNDA_AST_TYPES_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    AST_MODIFIER_PUBLIC = 0,
    AST_MODIFIER_PRIVATE,
    AST_MODIFIER_FINAL,
    AST_MODIFIER_EXPORT,
    AST_MODIFIER_STATIC,
    AST_MODIFIER_INTERNAL,
    AST_MODIFIER_THREAD_LOCAL
} AstModifier;

/* Primitive types, generated from surface/types.def. Alias spellings such
 * as `int` are not types: the parser replaces them with what they name. */
typedef enum {
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) AST_PRIMITIVE_##id,
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
} AstPrimitiveType;

typedef enum {
    AST_PRIMITIVE_KIND_SIGNED = 0,
    AST_PRIMITIVE_KIND_UNSIGNED,
    AST_PRIMITIVE_KIND_FLOAT,
    AST_PRIMITIVE_KIND_BOOL,
    AST_PRIMITIVE_KIND_CHAR,
    AST_PRIMITIVE_KIND_STRING
} AstPrimitiveKind;

typedef enum {
    AST_TYPE_VOID = 0,
    AST_TYPE_PRIMITIVE,
    AST_TYPE_ARR,
    AST_TYPE_PTR,
    AST_TYPE_NAMED,
    AST_TYPE_THREAD,
    AST_TYPE_MUTEX,
    AST_TYPE_FUTURE,
    AST_TYPE_ATOMIC,
    AST_TYPE_FUNCTION
} AstTypeKind;

typedef struct {
    bool  has_size;
    char *size_literal;
} AstArrayDimension;

typedef struct AstType AstType;
typedef struct AstParameterList AstParameterList;

typedef enum {
    AST_GENERIC_ARG_WILDCARD = 0,
    AST_GENERIC_ARG_TYPE
} AstGenericArgKind;

typedef struct AstGenericArg AstGenericArg;

struct AstGenericArg {
    AstGenericArgKind kind;
    AstType          *type;   /* NULL for wildcard */
};

typedef struct {
    AstGenericArg *items;
    size_t         count;
    size_t         capacity;
} AstGenericArgList;

struct AstType {
    AstTypeKind       kind;
    AstPrimitiveType  primitive;
    char             *name;              /* for AST_TYPE_NAMED */
    AstArrayDimension *dimensions;
    size_t            dimension_count;
    size_t            dimension_capacity;
    AstGenericArgList generic_args;
    /*
     * For AST_TYPE_FUNCTION, `(int32, string) -> bool`. The parameters have
     * types but no names worth keeping; they are a parameter list so that a
     * call through a value of this type is checked like any other call.
     */
    AstParameterList *function_parameters;
    AstType          *function_return_type;
};

typedef struct {
    int start_line;
    int start_column;
    int end_line;
    int end_column;
} AstSourceSpan;

typedef struct {
    char         **segments;
    size_t         count;
    size_t         capacity;
    AstSourceSpan  source_span;
    AstSourceSpan  tail_span;
} AstQualifiedName;

typedef struct AstExpression AstExpression;
typedef struct AstStatement AstStatement;
typedef struct AstTopLevelDecl AstTopLevelDecl;
typedef struct AstBlock AstBlock;

typedef struct {
    AstType       type;
    char         *name;
    AstSourceSpan name_span;
    AstExpression *default_expr;
    bool          is_varargs;
    bool          is_untyped;     /* true when declared with `var` (no type) */
    bool          is_block;       /* true when declared with `|var` (non-local return block) */
} AstParameter;

struct AstParameterList {
    AstParameter *items;
    size_t       count;
    size_t       capacity;
    /* The parameters of a function type, which have types but no names of
     * their own: each is named "argument N" for messages. */
    bool         types_only;
};

typedef struct {
    AstExpression **items;
    size_t        count;
    size_t        capacity;
} AstExpressionList;

typedef enum {
    AST_TEMPLATE_PART_TEXT = 0,
    AST_TEMPLATE_PART_EXPRESSION
} AstTemplatePartKind;

typedef struct {
    AstTemplatePartKind kind;
    union {
        char          *text;
        AstExpression *expression;
    } as;
} AstTemplatePart;

typedef struct {
    AstTemplatePart *items;
    size_t          count;
    size_t          capacity;
} AstTemplatePartList;

typedef enum {
    AST_LITERAL_INTEGER = 0,
    AST_LITERAL_FLOAT,
    AST_LITERAL_BOOL,
    AST_LITERAL_CHAR,
    AST_LITERAL_STRING,
    AST_LITERAL_TEMPLATE,
    AST_LITERAL_NULL
} AstLiteralKind;

typedef struct {
    AstLiteralKind kind;
    union {
        char                *text;
        bool                bool_value;
        AstTemplatePartList template_parts;
    } as;
} AstLiteral;

typedef enum {
    AST_ASSIGN_OP_ASSIGN = 0,
    AST_ASSIGN_OP_ADD,
    AST_ASSIGN_OP_SUBTRACT,
    AST_ASSIGN_OP_MULTIPLY,
    AST_ASSIGN_OP_DIVIDE,
    AST_ASSIGN_OP_MODULO,
    AST_ASSIGN_OP_BIT_AND,
    AST_ASSIGN_OP_BIT_OR,
    AST_ASSIGN_OP_BIT_XOR,
    AST_ASSIGN_OP_SHIFT_LEFT,
    AST_ASSIGN_OP_SHIFT_RIGHT
} AstAssignmentOperator;

typedef enum {
    AST_BINARY_OP_LOGICAL_OR = 0,
    AST_BINARY_OP_LOGICAL_AND,
    AST_BINARY_OP_BIT_OR,
    AST_BINARY_OP_BIT_NAND,
    AST_BINARY_OP_BIT_XOR,
    AST_BINARY_OP_BIT_XNOR,
    AST_BINARY_OP_BIT_AND,
    AST_BINARY_OP_EQUAL,
    AST_BINARY_OP_NOT_EQUAL,
    AST_BINARY_OP_LESS,
    AST_BINARY_OP_GREATER,
    AST_BINARY_OP_LESS_EQUAL,
    AST_BINARY_OP_GREATER_EQUAL,
    AST_BINARY_OP_SHIFT_LEFT,
    AST_BINARY_OP_SHIFT_RIGHT,
    AST_BINARY_OP_ADD,
    AST_BINARY_OP_SUBTRACT,
    AST_BINARY_OP_MULTIPLY,
    AST_BINARY_OP_DIVIDE,
    AST_BINARY_OP_MODULO
} AstBinaryOperator;

typedef enum {
    AST_UNARY_OP_LOGICAL_NOT = 0,
    AST_UNARY_OP_BITWISE_NOT,
    AST_UNARY_OP_NEGATE,
    AST_UNARY_OP_PLUS,
    AST_UNARY_OP_PRE_INCREMENT,
    AST_UNARY_OP_PRE_DECREMENT,
    AST_UNARY_OP_DEREF,
    AST_UNARY_OP_ADDRESS_OF
} AstUnaryOperator;

typedef enum {
    AST_LAMBDA_BODY_BLOCK = 0,
    AST_LAMBDA_BODY_EXPRESSION
} AstLambdaBodyKind;

typedef struct {
    AstLambdaBodyKind kind;
    union {
        AstBlock      *block;
        AstExpression *expression;
    } as;
} AstLambdaBody;

typedef struct {
    AstParameterList parameters;
    AstLambdaBody    body;
} AstLambdaExpression;

typedef struct {
    AstAssignmentOperator operator;
    AstExpression        *target;
    AstExpression        *value;
} AstAssignmentExpression;

typedef struct {
    AstExpression *condition;
    AstExpression *then_branch;
    AstExpression *else_branch;
} AstTernaryExpression;

typedef struct {
    AstBinaryOperator operator;
    AstExpression    *left;
    AstExpression    *right;
} AstBinaryExpression;

typedef struct {
    AstUnaryOperator operator;
    AstExpression   *operand;
} AstUnaryExpression;

#endif /* CALYNDA_AST_TYPES_H */
