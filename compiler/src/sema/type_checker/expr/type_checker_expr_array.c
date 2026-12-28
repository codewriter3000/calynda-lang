#include "type_checker_internal.h"

bool tc_check_array_literal(TypeChecker *checker,
                            const AstExpression *expression,
                            TypeCheckInfo *info) {
    CheckedType element_type = tc_checked_type_invalid();
    size_t i;

    if (expression->as.array_literal.elements.count == 0) {
        /* `[]` has no elements to take a type from: it is an array of
         * unknown element type, which any array type accepts. */
        CheckedType empty_type = tc_checked_type_external();

        empty_type.array_depth = 1;
        *info = tc_type_check_info_make(empty_type);
        return true;
    }
    for (i = 0; i < expression->as.array_literal.elements.count; i++) {
        const TypeCheckInfo *element_info = tc_check_expression(checker,
                                                                expression->as.array_literal.elements.items[i]);
        CheckedType candidate_type;

        if (!element_info) {
            return false;
        }

        candidate_type = tc_type_check_source_type(element_info);
        if (candidate_type.kind == CHECKED_TYPE_VOID ||
            candidate_type.kind == CHECKED_TYPE_NULL) {
            tc_set_error_at(checker,
                            expression->as.array_literal.elements.items[i]->source_span,
                            NULL,
                            "Array literal elements cannot have type %s.",
                            candidate_type.kind == CHECKED_TYPE_VOID
                                ? "void"
                                : "null");
            return false;
        }

        if (i == 0) {
            element_type = candidate_type;
        } else if (!tc_merge_types_for_inference(element_type,
                                                 candidate_type,
                                                 &element_type)) {
            char left_text[64], right_text[64];
            checked_type_to_string(element_type, left_text, sizeof(left_text));
            checked_type_to_string(candidate_type, right_text, sizeof(right_text));
            tc_set_error_at(checker,
                            expression->as.array_literal.elements.items[i]->source_span,
                            &expression->as.array_literal.elements.items[0]->source_span,
                            "Array literal elements must have compatible types, but got %s and %s.",
                            left_text,
                            right_text);
            return false;
        }
    }

    if (element_type.kind != CHECKED_TYPE_VALUE &&
        element_type.kind != CHECKED_TYPE_FUNCTION) {
        tc_set_error_at(checker, expression->source_span, NULL,
                        "Array literal element type cannot be inferred from external values.");
        return false;
    }

    {
        CheckedType array_type;

        if (!tc_checked_type_prepend_array_extent(checker,
                                                  element_type,
                                                  true,
                                                  (unsigned long long)
                                                      expression->as.array_literal.elements.count,
                                                  &array_type)) {
            return false;
        }

        *info = tc_type_check_info_make(array_type);
    }
    return true;
}
