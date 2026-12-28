#include "ast_dump_internal.h"

const char *ast_dump_modifier_name(AstModifier modifier) {
    switch (modifier) {
    case AST_MODIFIER_PUBLIC:
        return "public";
    case AST_MODIFIER_PRIVATE:
        return "private";
    case AST_MODIFIER_FINAL:
        return "final";
    case AST_MODIFIER_EXPORT:
        return "export";
    case AST_MODIFIER_STATIC:
        return "static";
    case AST_MODIFIER_INTERNAL:
        return "internal";
    case AST_MODIFIER_THREAD_LOCAL:
        return "thread_local";
    }

    return "unknown";
}

const char *ast_dump_primitive_type_name(AstPrimitiveType primitive) {
    return ast_primitive_type_name(primitive);
}

const char *ast_dump_assignment_operator_name(AstAssignmentOperator operator) {
    switch (operator) {
    case AST_ASSIGN_OP_ASSIGN:
        return "=";
    case AST_ASSIGN_OP_ADD:
        return "+=";
    case AST_ASSIGN_OP_SUBTRACT:
        return "-=";
    case AST_ASSIGN_OP_MULTIPLY:
        return "*=";
    case AST_ASSIGN_OP_DIVIDE:
        return "/=";
    case AST_ASSIGN_OP_MODULO:
        return "%=";
    case AST_ASSIGN_OP_BIT_AND:
        return "&=";
    case AST_ASSIGN_OP_BIT_OR:
        return "|=";
    case AST_ASSIGN_OP_BIT_XOR:
        return "^=";
    case AST_ASSIGN_OP_SHIFT_LEFT:
        return "<<=";
    case AST_ASSIGN_OP_SHIFT_RIGHT:
        return ">>=";
    }

    return "?=";
}

const char *ast_dump_binary_operator_name(AstBinaryOperator operator) {
    switch (operator) {
    case AST_BINARY_OP_LOGICAL_OR:
        return "||";
    case AST_BINARY_OP_LOGICAL_AND:
        return "&&";
    case AST_BINARY_OP_BIT_OR:
        return "|";
    case AST_BINARY_OP_BIT_NAND:
        return "~&";
    case AST_BINARY_OP_BIT_XOR:
        return "^";
    case AST_BINARY_OP_BIT_XNOR:
        return "~^";
    case AST_BINARY_OP_BIT_AND:
        return "&";
    case AST_BINARY_OP_EQUAL:
        return "==";
    case AST_BINARY_OP_NOT_EQUAL:
        return "!=";
    case AST_BINARY_OP_LESS:
        return "<";
    case AST_BINARY_OP_GREATER:
        return ">";
    case AST_BINARY_OP_LESS_EQUAL:
        return "<=";
    case AST_BINARY_OP_GREATER_EQUAL:
        return ">=";
    case AST_BINARY_OP_SHIFT_LEFT:
        return "<<";
    case AST_BINARY_OP_SHIFT_RIGHT:
        return ">>";
    case AST_BINARY_OP_ADD:
        return "+";
    case AST_BINARY_OP_SUBTRACT:
        return "-";
    case AST_BINARY_OP_MULTIPLY:
        return "*";
    case AST_BINARY_OP_DIVIDE:
        return "/";
    case AST_BINARY_OP_MODULO:
        return "%";
    }

    return "?";
}

const char *ast_dump_unary_operator_name(AstUnaryOperator operator) {
    switch (operator) {
    case AST_UNARY_OP_LOGICAL_NOT:
        return "!";
    case AST_UNARY_OP_BITWISE_NOT:
        return "~";
    case AST_UNARY_OP_NEGATE:
        return "-";
    case AST_UNARY_OP_PLUS:
        return "+";
    case AST_UNARY_OP_PRE_INCREMENT:
        return "++";
    case AST_UNARY_OP_PRE_DECREMENT:
        return "--";
    case AST_UNARY_OP_DEREF:
        return "*";
    case AST_UNARY_OP_ADDRESS_OF:
        return "&";
    }

    return "?";
}
