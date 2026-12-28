#include <limits.h>
#include "type_checker_internal.h"

static bool tc_checked_type_is_pointer_like_named(CheckedType type) {
    if (type.kind != CHECKED_TYPE_NAMED || type.name == NULL) {
        return false;
    }

    return strcmp(type.name, "ptr") == 0 || strcmp(type.name, "mmio") == 0;
}

static bool tc_parse_array_size_literal(const char *text,
                                        unsigned long long *value_out) {
    char *end = NULL;
    unsigned long long value;

    if (!text || text[0] == '\0') {
        return false;
    }

    errno = 0;
    value = strtoull(text, &end, 10);
    if (errno != 0 || !end || *end != '\0') {
        return false;
    }

    if (value_out) {
        *value_out = value;
    }
    return true;
}

static bool tc_copy_ast_array_extents(TypeChecker *checker,
                                      const AstType *type,
                                      CheckedType *checked_type) {
    ArrayExtent *array_extents;
    size_t i;

    if (!checker || !type || !checked_type) {
        return false;
    }

    if (checked_type->array_depth == 0) {
        checked_type->array_extents = NULL;
        return true;
    }

    if (!tc_allocate_owned_array_extents(checker,
                                         checked_type->array_depth,
                                         &array_extents)) {
        return false;
    }

    for (i = 0; i < checked_type->array_depth; i++) {
        if (type->dimensions[i].has_size) {
            unsigned long long size_value = 0;

            if (!tc_parse_array_size_literal(type->dimensions[i].size_literal, &size_value) ||
                size_value == 0) {
                tc_set_error(checker,
                             "Internal error: invalid checked array extent '%s'.",
                             type->dimensions[i].size_literal
                                 ? type->dimensions[i].size_literal
                                 : "<missing>");
                return false;
            }

            array_extents[i].has_size = true;
            array_extents[i].size = size_value;
        }
    }

    checked_type->array_extents = array_extents;
    return true;
}

static CheckedType tc_checked_type_from_generic_ast(TypeChecker *checker,
                                                    const AstType *type) {
    CheckedType result;

    if (!type) {
        return tc_checked_type_invalid();
    }

    switch (type->kind) {
    case AST_TYPE_VOID:
        result = tc_checked_type_void();
        break;
    case AST_TYPE_PRIMITIVE:
        result = tc_checked_type_value(type->primitive, type->dimension_count);
        break;
    case AST_TYPE_ARR:
        result = tc_checked_type_named("arr",
                                       type->generic_args.count,
                                       type->dimension_count);
        break;
    case AST_TYPE_PTR:
        result = tc_checked_type_named("ptr", 1, type->dimension_count);
        break;
    case AST_TYPE_NAMED:
        result = tc_checked_type_named(type->name,
                                       type->generic_args.count,
                                       type->dimension_count);
        break;
    case AST_TYPE_THREAD:
        result = tc_checked_type_named("Thread", 0, type->dimension_count);
        break;
    case AST_TYPE_MUTEX:
        result = tc_checked_type_named("Mutex", 0, type->dimension_count);
        break;
    case AST_TYPE_FUTURE:
        result = tc_checked_type_named("Future", 1, type->dimension_count);
        break;
    case AST_TYPE_ATOMIC:
        result = tc_checked_type_named("Atomic", 1, type->dimension_count);
        break;
    case AST_TYPE_FUNCTION:
        result = tc_checked_type_function(
            checker, type->function_parameters,
            tc_checked_type_from_ast_type(checker, type->function_return_type));
        if (result.kind != CHECKED_TYPE_FUNCTION) {
            return tc_checked_type_invalid();
        }
        result.array_depth = type->dimension_count;
        break;
    default:
        return tc_checked_type_invalid();
    }

    if (result.array_depth > 0 &&
        !tc_copy_ast_array_extents(checker, type, &result)) {
        return tc_checked_type_invalid();
    }

    return result;
}

static bool tc_checked_type_array_extents_assignable(CheckedType target,
                                                     CheckedType source) {
    size_t i;

    if (target.array_depth != source.array_depth) {
        return false;
    }

    for (i = 0; i < target.array_depth; i++) {
        bool target_has_size = false;
        bool source_has_size = false;
        unsigned long long target_size = 0;
        unsigned long long source_size = 0;

        if (!tc_checked_type_array_extent(target, i, &target_has_size, &target_size) ||
            !tc_checked_type_array_extent(source, i, &source_has_size, &source_size)) {
            return false;
        }

        if (target_has_size && (!source_has_size || target_size != source_size)) {
            return false;
        }
    }

    return true;
}

static bool tc_checked_type_is_float(CheckedType type) {
    return type.kind == CHECKED_TYPE_VALUE && type.array_depth == 0 &&
           tc_primitive_is_float(type.primitive);
}

CheckedType tc_promote_numeric_types(CheckedType left, CheckedType right) {
    int width;

    if (!tc_checked_type_is_numeric(left) || !tc_checked_type_is_numeric(right)) {
        return tc_checked_type_invalid();
    }

    /* If either operand is the 'num' supertype, result stays 'num'. num is
     * an integer type, so it does not mix with a float. */
    if (tc_checked_type_is_num(left) || tc_checked_type_is_num(right)) {
        if (tc_checked_type_is_float(left) || tc_checked_type_is_float(right)) {
            return tc_checked_type_invalid();
        }
        return tc_checked_type_named("num", 0, 0);
    }

    if (tc_primitive_is_float(left.primitive) || tc_primitive_is_float(right.primitive)) {
        if (left.primitive == AST_PRIMITIVE_FLOAT64 || right.primitive == AST_PRIMITIVE_FLOAT64) {
            return tc_checked_type_value(AST_PRIMITIVE_FLOAT64, 0);
        }
        return tc_checked_type_value(AST_PRIMITIVE_FLOAT32, 0);
    }

    width = tc_primitive_width(left.primitive);
    if (tc_primitive_width(right.primitive) > width) {
        width = tc_primitive_width(right.primitive);
    }

    if (tc_primitive_is_signed(left.primitive) == tc_primitive_is_signed(right.primitive)) {
        return tc_primitive_is_signed(left.primitive)
                   ? tc_checked_type_value(tc_signed_primitive_for_width(width), 0)
                   : tc_checked_type_value(tc_unsigned_primitive_for_width(width), 0);
    }

    if (width < 64) {
        return tc_checked_type_value(AST_PRIMITIVE_INT64, 0);
    }

    if (!tc_primitive_is_signed(left.primitive) || !tc_primitive_is_signed(right.primitive)) {
        return tc_checked_type_value(AST_PRIMITIVE_UINT64, 0);
    }

    return tc_checked_type_value(AST_PRIMITIVE_INT64, 0);
}

CheckedType tc_checked_type_from_resolved_type(ResolvedType type) {
    CheckedType checked;

    switch (type.kind) {
    case RESOLVED_TYPE_INVALID:
        return tc_checked_type_invalid();
    case RESOLVED_TYPE_VOID:
        return tc_checked_type_void();
    case RESOLVED_TYPE_VALUE:
        checked = tc_checked_type_value(type.primitive, type.array_depth);
        checked.array_extents = type.array_extents;
        return checked;
    case RESOLVED_TYPE_NAMED:
        checked = tc_checked_type_named(type.name,
                                        type.generic_arg_count,
                                        type.array_depth);
        checked.array_extents = type.array_extents;
        return checked;
    case RESOLVED_TYPE_FUNCTION:
        /* Needs the checker: see tc_checked_type_from_ast_type. */
        return tc_checked_type_invalid();
    }

    return tc_checked_type_invalid();
}

CheckedType tc_checked_type_from_ast_type(TypeChecker *checker, const AstType *type) {
    const ResolvedType *resolved_type;
    CheckedType result;

    if (!checker || !type) {
        return tc_checked_type_invalid();
    }

    resolved_type = type_resolver_get_type(&checker->resolver, type);
    if (!resolved_type) {
        /*
         * Archive-import metadata carries standalone AstType nodes for exported
         * callable/value signatures. Those nodes are not part of the program AST
         * walked by the resolver, so they legitimately have no resolver entry.
         * Fall back to structural conversion in that case.
         */
        result = tc_checked_type_from_generic_ast(checker, type);
    } else if (resolved_type->kind == RESOLVED_TYPE_FUNCTION) {
        /* Through an alias the function type is the alias's target, and
         * the array dimensions are the ones written at this use. */
        const AstType *function_type = resolved_type->function_type;

        result = tc_checked_type_function(
            checker, function_type->function_parameters,
            tc_checked_type_from_ast_type(checker, function_type->function_return_type));
        if (result.kind != CHECKED_TYPE_FUNCTION) {
            return tc_checked_type_invalid();
        }
        result.array_depth = resolved_type->array_depth;
        result.array_extents = resolved_type->array_extents;
    } else {
        result = tc_checked_type_from_resolved_type(*resolved_type);
    }

    /* Detect ptr<T, checked> — the "checked" second arg is a bounds-check qualifier. */
    if (type->kind == AST_TYPE_PTR &&
        type->generic_args.count == 2 &&
        type->generic_args.items[1].kind == AST_GENERIC_ARG_TYPE &&
        type->generic_args.items[1].type != NULL &&
        type->generic_args.items[1].type->kind == AST_TYPE_NAMED &&
        type->generic_args.items[1].type->name != NULL &&
        strcmp(type->generic_args.items[1].type->name, "checked") == 0) {
        result.is_bounds_checked = true;
        result.generic_arg_count = 1; /* treat "checked" as a qualifier, not a type arg */
    }

    return result;
}

CheckedType tc_checked_type_from_cast_target(TypeChecker *checker,
                                             const AstExpression *expression) {
    const ResolvedType *resolved_type;

    if (!checker || !expression) {
        return tc_checked_type_invalid();
    }

    resolved_type = type_resolver_get_cast_target_type(&checker->resolver, expression);
    if (!resolved_type) {
        tc_set_error(checker,
                     "Internal error: missing resolved cast target type.");
        return tc_checked_type_invalid();
    }

    return tc_checked_type_from_resolved_type(*resolved_type);
}

bool tc_checked_type_assignable(CheckedType target, CheckedType source) {
    if (target.kind == CHECKED_TYPE_INVALID || source.kind == CHECKED_TYPE_INVALID) {
        return false;
    }

    if (tc_checked_type_equals(target, source)) {
        return true;
    }

    /*
     * Function types match exactly: (int32) -> int64 is not an (int8) ->
     * int32, because a call through the value passes its arguments in the
     * form the type says. Only the array lengths may differ the way they
     * may for any array.
     */
    if (target.kind == CHECKED_TYPE_FUNCTION && source.kind == CHECKED_TYPE_FUNCTION) {
        CheckedType target_element = target;
        CheckedType source_element = source;

        target_element.array_depth = 0;
        target_element.array_extents = NULL;
        source_element.array_depth = 0;
        source_element.array_extents = NULL;
        return tc_checked_type_equals(target_element, source_element) &&
               tc_checked_type_array_extents_assignable(target, source);
    }
    if (target.kind == CHECKED_TYPE_FUNCTION && source.kind == CHECKED_TYPE_NULL) {
        return true;
    }
    if (source.kind == CHECKED_TYPE_FUNCTION && target.kind != CHECKED_TYPE_EXTERNAL &&
        target.kind != CHECKED_TYPE_VOID) {
        return false;
    }
    /* An untyped value may hold any function, or none: nothing checks its
     * signature, so it cannot stand in for a typed one. It can still be
     * called as it is. */
    if (target.kind == CHECKED_TYPE_FUNCTION && source.kind == CHECKED_TYPE_EXTERNAL) {
        return false;
    }

    if (target.kind == CHECKED_TYPE_VOID) {
        return source.kind == CHECKED_TYPE_VOID ||
               source.kind == CHECKED_TYPE_NULL ||
               source.kind == CHECKED_TYPE_EXTERNAL;
    }

    if (source.kind == CHECKED_TYPE_VOID) {
        return false;
    }

    if (target.kind == CHECKED_TYPE_EXTERNAL) {
        return source.kind != CHECKED_TYPE_VOID;
    }

    if (source.kind == CHECKED_TYPE_EXTERNAL) {
        /* An empty array literal is an array: it cannot become a scalar. */
        if (source.array_depth > 0 && target.array_depth == 0 &&
            !(target.kind == CHECKED_TYPE_NAMED && target.name &&
              strcmp(target.name, "arr") == 0)) {
            return false;
        }
        return target.kind != CHECKED_TYPE_VOID;
    }

    /*
     * num stands for any integer type, and any integer type accepts num. A
     * function written against num is compiled once, with integer
     * instructions, so a float cannot pass through it.
     */
    if (tc_checked_type_is_num(target)) {
        return tc_checked_type_is_numeric(source) && !tc_checked_type_is_float(source);
    }
    if (tc_checked_type_is_num(source)) {
        return tc_checked_type_is_numeric(target) && !tc_checked_type_is_float(target);
    }

    if (target.kind == CHECKED_TYPE_VALUE && source.kind == CHECKED_TYPE_NULL) {
        return tc_checked_type_is_reference_like(target);
    }

    if (target.kind == CHECKED_TYPE_VALUE && source.kind == CHECKED_TYPE_VALUE) {
        if (target.array_depth != source.array_depth) {
            return false;
        }

        if (!tc_checked_type_array_extents_assignable(target, source)) {
            return false;
        }

        if (target.array_depth == 0 &&
            tc_checked_type_is_numeric(target) && tc_checked_type_is_numeric(source)) {
            return true;
        }

        return tc_primitive_canonical(target.primitive) ==
               tc_primitive_canonical(source.primitive);
    }

    if (target.kind == CHECKED_TYPE_NAMED && source.kind == CHECKED_TYPE_NAMED &&
        target.generic_arg_count == source.generic_arg_count &&
        target.array_depth == source.array_depth &&
        tc_checked_type_array_extents_assignable(target, source)) {
        if (!target.name || !source.name) {
            return target.name == source.name;
        }
        if (strcmp(target.name, source.name) == 0) {
            return true;
        }
    }

    /* arr<?> accepts any single-dimension primitive array, string
     * (which is semantically an array of char), or another arr<?> */
    if (tc_checked_type_is_hetero_array(target)) {
        if (source.kind == CHECKED_TYPE_VALUE && source.array_depth == 1) {
            return true;
        }
        if (tc_checked_type_is_string(source)) {
            return true;
        }
        if (tc_checked_type_is_hetero_array(source)) {
            return true;
        }
    }

    /* ptr<T>/mmio<T> are typed integral aliases — integers and pointer-like values can cross-assign */
    {
        bool src_ptr = tc_checked_type_is_pointer_like_named(source);
        bool tgt_ptr = tc_checked_type_is_pointer_like_named(target);
        bool src_i64 = source.kind == CHECKED_TYPE_VALUE && source.array_depth == 0 &&
                       tc_checked_type_is_integral(source);
        bool tgt_i64 = target.kind == CHECKED_TYPE_VALUE && target.array_depth == 0 &&
                       tc_checked_type_is_integral(target);
        if ((src_ptr && tgt_i64) || (tgt_ptr && src_i64) || (src_ptr && tgt_ptr)) {
            return true;
        }
    }

    return false;
}

bool tc_merge_types_for_inference(CheckedType left, CheckedType right,
                                  CheckedType *merged) {
    if (!merged) {
        return false;
    }

    if (tc_checked_type_equals(left, right)) {
        *merged = left;
        return true;
    }

    if (left.kind == CHECKED_TYPE_EXTERNAL && right.kind == CHECKED_TYPE_EXTERNAL) {
        *merged = tc_checked_type_external();
        return true;
    }

    /* An untyped value beside a function stays untyped: nothing says it
     * has the function's signature. */
    if ((left.kind == CHECKED_TYPE_EXTERNAL && right.kind == CHECKED_TYPE_FUNCTION) ||
        (right.kind == CHECKED_TYPE_EXTERNAL && left.kind == CHECKED_TYPE_FUNCTION)) {
        *merged = tc_checked_type_external();
        return true;
    }

    /* One side is external (dynamically typed): yield the concrete type */
    if (left.kind == CHECKED_TYPE_EXTERNAL && right.kind != CHECKED_TYPE_VOID) {
        *merged = right;
        return true;
    }
    if (right.kind == CHECKED_TYPE_EXTERNAL && left.kind != CHECKED_TYPE_VOID) {
        *merged = left;
        return true;
    }

    /* num + any integer = num */
    if (tc_checked_type_is_num(left) && tc_checked_type_is_numeric(right) &&
        !tc_checked_type_is_float(right)) {
        *merged = left;
        return true;
    }
    if (tc_checked_type_is_num(right) && tc_checked_type_is_numeric(left) &&
        !tc_checked_type_is_float(left)) {
        *merged = right;
        return true;
    }

    if (left.kind == CHECKED_TYPE_VALUE && right.kind == CHECKED_TYPE_VALUE &&
        left.array_depth == 0 && right.array_depth == 0 &&
        tc_checked_type_is_numeric(left) && tc_checked_type_is_numeric(right)) {
        *merged = tc_promote_numeric_types(left, right);
        return true;
    }

    return false;
}

bool tc_merge_return_types(CheckedType left, CheckedType right,
                           CheckedType *merged) {
    if ((left.kind == CHECKED_TYPE_VOID && right.kind == CHECKED_TYPE_NULL) ||
        (left.kind == CHECKED_TYPE_NULL && right.kind == CHECKED_TYPE_VOID)) {
        *merged = tc_checked_type_void();
        return true;
    }

    return tc_merge_types_for_inference(left, right, merged);
}

/*
 * What is known about a value of `type`. A value of function type can be
 * called, so the parameters and return type come with it: this is what
 * makes a function read from a variable, an array or another function's
 * result callable.
 */
TypeCheckInfo tc_type_check_info_make(CheckedType type) {
    TypeCheckInfo info;

    memset(&info, 0, sizeof(info));
    info.type = type;
    if (tc_checked_type_is_function(type)) {
        info.is_callable = true;
        info.callable_return_type = type.function->return_type;
        info.parameters = type.function->parameters;
    }
    return info;
}

/*
 * A function taking `parameters` and returning `return_type`. Its type is
 * the function type. Without a parameter list (a member of an external
 * value, a union constructor) only the return type is known, and the type
 * stays what the caller sets.
 */
TypeCheckInfo tc_type_check_info_make_callable(TypeChecker *checker,
                                               CheckedType return_type,
                                               const AstParameterList *parameters) {
    TypeCheckInfo info;

    if (checker && parameters) {
        CheckedType function_type = tc_checked_type_function(checker, parameters, return_type);

        if (function_type.kind == CHECKED_TYPE_FUNCTION) {
            return tc_type_check_info_make(function_type);
        }
    }
    info = tc_type_check_info_make(return_type);
    info.is_callable = true;
    info.callable_return_type = return_type;
    info.parameters = parameters;
    return info;
}

TypeCheckInfo tc_type_check_info_make_external_value(void) {
    return tc_type_check_info_make(tc_checked_type_external());
}

TypeCheckInfo tc_type_check_info_make_external_callable(void) {
    TypeCheckInfo info = tc_type_check_info_make_callable(NULL, tc_checked_type_external(), NULL);
    info.type = tc_checked_type_external();
    return info;
}

void tc_type_check_info_set_first_generic_arg(TypeCheckInfo *info,
                                              CheckedType generic_arg_type) {
    if (!info) {
        return;
    }

    info->has_first_generic_arg = true;
    info->first_generic_arg_type = generic_arg_type;
}

bool tc_checked_type_first_generic_arg_from_ast_type(TypeChecker *checker,
                                                     const AstType *type,
                                                     CheckedType *generic_arg_type) {
    bool supported_generic_host = false;

    if (!checker || !type || !generic_arg_type ||
        type->generic_args.count == 0 ||
        type->generic_args.items[0].kind != AST_GENERIC_ARG_TYPE ||
        !type->generic_args.items[0].type) {
        return false;
    }

    supported_generic_host = type->kind == AST_TYPE_FUTURE ||
                             type->kind == AST_TYPE_ATOMIC ||
                             type->kind == AST_TYPE_PTR ||
                             (type->kind == AST_TYPE_NAMED &&
                              type->name != NULL &&
                              (strcmp(type->name, "Future") == 0 ||
                               strcmp(type->name, "Atomic") == 0 ||
                               strcmp(type->name, "mmio") == 0 ||
                               strcmp(type->name, "ptr") == 0));
    if (!supported_generic_host) {
        return false;
    }

    *generic_arg_type = tc_checked_type_from_generic_ast(checker,
                                                        type->generic_args.items[0].type);
    return generic_arg_type->kind != CHECKED_TYPE_INVALID;
}

bool tc_type_check_info_first_generic_arg(TypeChecker *checker,
                                          const TypeCheckInfo *info,
                                          const AstType *fallback_type,
                                          CheckedType *generic_arg_type) {
    if (!generic_arg_type) {
        return false;
    }

    if (info && info->has_first_generic_arg) {
        *generic_arg_type = info->first_generic_arg_type;
        return true;
    }

    return tc_checked_type_first_generic_arg_from_ast_type(checker,
                                                           fallback_type,
                                                           generic_arg_type);
}

CheckedType tc_type_check_source_type(const TypeCheckInfo *info) {
    if (!info) {
        return tc_checked_type_invalid();
    }

    /* A function value's type is its function type. The other callables
     * (a method such as mutex.lock, a union constructor) are only ever
     * called, and stand for what the call produces. */
    if (info->is_callable && info->type.kind != CHECKED_TYPE_FUNCTION) {
        return info->callable_return_type;
    }
    return info->type;
}

const AstSourceSpan *tc_block_context_related_span(const BlockContext *context,
                                                   AstSourceSpan primary_span) {
    if (!context || !context->has_related_span ||
        !tc_source_span_is_valid(context->related_span)) {
        return NULL;
    }

    if (tc_source_span_is_valid(primary_span) &&
        primary_span.start_line == context->related_span.start_line &&
        primary_span.start_column == context->related_span.start_column) {
        return NULL;
    }

    return &context->related_span;
}

bool tc_source_span_is_valid(AstSourceSpan span) {
    return span.start_line > 0 && span.start_column > 0;
}

/* ------------------------------------------------------------------ */
/*  Integer ranges: literals must fit, narrowing must be explicit       */
/* ------------------------------------------------------------------ */

typedef struct {
    bool               negative;
    unsigned long long magnitude;
} TcConstInt;

/* Width and signedness of a scalar integer type. char holds a Unicode code
 * point: unsigned, 21 bits. */
static bool tc_integer_shape(CheckedType type, int *bits, bool *is_signed) {
    if (type.kind != CHECKED_TYPE_VALUE || type.array_depth != 0) {
        return false;
    }
    switch (tc_primitive_canonical(type.primitive)) {
    case AST_PRIMITIVE_INT8:   *bits = 8;  *is_signed = true;  return true;
    case AST_PRIMITIVE_INT16:  *bits = 16; *is_signed = true;  return true;
    case AST_PRIMITIVE_INT32:  *bits = 32; *is_signed = true;  return true;
    case AST_PRIMITIVE_INT64:  *bits = 64; *is_signed = true;  return true;
    case AST_PRIMITIVE_UINT8:  *bits = 8;  *is_signed = false; return true;
    case AST_PRIMITIVE_UINT16: *bits = 16; *is_signed = false; return true;
    case AST_PRIMITIVE_UINT32: *bits = 32; *is_signed = false; return true;
    case AST_PRIMITIVE_UINT64: *bits = 64; *is_signed = false; return true;
    case AST_PRIMITIVE_CHAR:   *bits = 21; *is_signed = false; return true;
    default:
        return false;
    }
}

static bool tc_const_int_to_signed(TcConstInt value, long long *out) {
    if (!value.negative) {
        if (value.magnitude > (unsigned long long)LLONG_MAX) {
            return false;
        }
        *out = (long long)value.magnitude;
        return true;
    }
    if (value.magnitude > (unsigned long long)LLONG_MAX + 1ULL) {
        return false;
    }
    *out = value.magnitude == (unsigned long long)LLONG_MAX + 1ULL
        ? LLONG_MIN
        : -(long long)value.magnitude;
    return true;
}

static TcConstInt tc_const_int_from_signed(long long value) {
    TcConstInt result;

    result.negative = value < 0;
    result.magnitude = value < 0 ? 0ULL - (unsigned long long)value : (unsigned long long)value;
    return result;
}

/* Evaluates an integer constant expression: literals combined with unary
 * and binary arithmetic. Returns false for anything else, or on overflow. */
static bool tc_eval_const_int(const AstExpression *expression, TcConstInt *out) {
    TcConstInt left;
    TcConstInt right;
    long long l;
    long long r;
    long long result;

    if (!expression) {
        return false;
    }
    switch (expression->kind) {
    case AST_EXPR_GROUPING:
        return tc_eval_const_int(expression->as.grouping.inner, out);
    case AST_EXPR_LITERAL:
        if (expression->as.literal.kind != AST_LITERAL_INTEGER) {
            return false;
        }
        out->negative = false;
        return ast_parse_integer_literal(expression->as.literal.as.text, &out->magnitude);
    case AST_EXPR_UNARY:
        if (!tc_eval_const_int(expression->as.unary.operand, &left)) {
            return false;
        }
        switch (expression->as.unary.operator) {
        case AST_UNARY_OP_PLUS:
            *out = left;
            return true;
        case AST_UNARY_OP_NEGATE:
            out->magnitude = left.magnitude;
            out->negative = !left.negative && left.magnitude != 0;
            return true;
        case AST_UNARY_OP_BITWISE_NOT:
            if (!tc_const_int_to_signed(left, &l)) {
                return false;
            }
            *out = tc_const_int_from_signed(~l);
            return true;
        default:
            return false;
        }
    case AST_EXPR_BINARY:
        if (!tc_eval_const_int(expression->as.binary.left, &left) ||
            !tc_eval_const_int(expression->as.binary.right, &right) ||
            !tc_const_int_to_signed(left, &l) ||
            !tc_const_int_to_signed(right, &r)) {
            return false;
        }
        switch (expression->as.binary.operator) {
        case AST_BINARY_OP_ADD:
            if (__builtin_add_overflow(l, r, &result)) return false;
            break;
        case AST_BINARY_OP_SUBTRACT:
            if (__builtin_sub_overflow(l, r, &result)) return false;
            break;
        case AST_BINARY_OP_MULTIPLY:
            if (__builtin_mul_overflow(l, r, &result)) return false;
            break;
        case AST_BINARY_OP_DIVIDE:
            if (r == 0 || (l == LLONG_MIN && r == -1)) return false;
            result = l / r;
            break;
        case AST_BINARY_OP_MODULO:
            if (r == 0 || (l == LLONG_MIN && r == -1)) return false;
            result = l % r;
            break;
        case AST_BINARY_OP_BIT_AND: result = l & r; break;
        case AST_BINARY_OP_BIT_OR:  result = l | r; break;
        case AST_BINARY_OP_BIT_XOR: result = l ^ r; break;
        case AST_BINARY_OP_SHIFT_LEFT:
            if (l < 0 || r < 0 || r > 62 || l > (LLONG_MAX >> r)) return false;
            result = l << r;
            break;
        case AST_BINARY_OP_SHIFT_RIGHT:
            if (l < 0 || r < 0 || r > 63) return false;
            result = l >> r;
            break;
        default:
            return false;
        }
        *out = tc_const_int_from_signed(result);
        return true;
    default:
        return false;
    }
}

static bool tc_const_int_fits(TcConstInt value, int bits, bool is_signed) {
    if (is_signed) {
        unsigned long long limit = 1ULL << (bits - 1);

        return value.negative ? value.magnitude <= limit : value.magnitude <= limit - 1;
    }
    if (value.negative) {
        return false;
    }
    return bits >= 64 || value.magnitude <= (1ULL << bits) - 1ULL -
                                             (bits == 21 ? (0x1FFFFFULL - 0x10FFFFULL) : 0ULL);
}

/*
 * The smallest type an integer literal has: int32, then int64, then uint64.
 * Sets *out and returns true; returns false if the literal fits nowhere.
 */
bool tc_integer_literal_type(const char *text, CheckedType *out) {
    unsigned long long value;

    if (!ast_parse_integer_literal(text, &value)) {
        return false;
    }
    if (value <= 2147483647ULL) {
        *out = tc_checked_type_value(AST_PRIMITIVE_INT32, 0);
    } else if (value <= (unsigned long long)LLONG_MAX) {
        *out = tc_checked_type_value(AST_PRIMITIVE_INT64, 0);
    } else {
        *out = tc_checked_type_value(AST_PRIMITIVE_UINT64, 0);
    }
    return true;
}

/*
 * An integer value may be stored into a different integer type only when
 * nothing can be lost: the target holds every value of the source type, or
 * the source is a constant that fits. Anything else needs an explicit cast.
 * (Stores do not truncate, so a silent narrowing leaves an out-of-range
 * value in the narrower variable.)
 *
 * Returns false after reporting an error.
 */
bool tc_check_integer_conversion(TypeChecker *checker,
                                 CheckedType target,
                                 CheckedType source,
                                 const AstExpression *source_expression) {
    int target_bits;
    int source_bits;
    bool target_signed;
    bool source_signed;
    TcConstInt constant;
    char target_text[64];
    char source_text[64];

    const AstExpression *stripped = source_expression;

    while (stripped && stripped->kind == AST_EXPR_GROUPING) {
        stripped = stripped->as.grouping.inner;
    }
    /* deref() and friends read raw memory inside `manual`; what the word
     * means is up to the programmer, as with every manual operation. */
    if (!checker || !stripped || stripped->kind == AST_EXPR_MEMORY_OP ||
        !tc_integer_shape(target, &target_bits, &target_signed) ||
        !tc_integer_shape(source, &source_bits, &source_signed)) {
        return true;
    }
    if (target_signed == source_signed ? target_bits >= source_bits
                                       : (target_signed && target_bits > source_bits)) {
        return true;
    }

    checked_type_to_string(target, target_text, sizeof(target_text));
    checked_type_to_string(source, source_text, sizeof(source_text));
    if (tc_eval_const_int(source_expression, &constant)) {
        if (tc_const_int_fits(constant, target_bits, target_signed)) {
            return true;
        }
        tc_set_error_at(checker,
                        source_expression->source_span,
                        NULL,
                        "Integer value %s%llu is out of range for type %s.",
                        constant.negative ? "-" : "",
                        constant.magnitude,
                        target_text);
        return false;
    }

    tc_set_error_at(checker,
                    source_expression->source_span,
                    NULL,
                    "Cannot implicitly narrow %s to %s: the value may not fit. Write an explicit cast, %s(...), if truncation is intended.",
                    source_text,
                    target_text,
                    target_text);
    return false;
}
