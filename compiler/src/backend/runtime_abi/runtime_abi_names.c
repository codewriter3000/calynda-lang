#include "runtime_abi.h"

#include <stdio.h>
#include <string.h>
#include "builtins.h"

const char *runtime_abi_argument_role_name(RuntimeAbiArgumentRole role) {
    switch (role) {
    case RUNTIME_ABI_ARG_UNIT_LABEL:
        return "unit_label";
    case RUNTIME_ABI_ARG_CAPTURE_COUNT:
        return "capture_count";
    case RUNTIME_ABI_ARG_CAPTURE_PACK:
        return "capture_pack";
    case RUNTIME_ABI_ARG_CALLABLE_VALUE:
        return "callable";
    case RUNTIME_ABI_ARG_ARGUMENT_COUNT:
        return "argument_count";
    case RUNTIME_ABI_ARG_ARGUMENT_PACK:
        return "argument_pack";
    case RUNTIME_ABI_ARG_TARGET_VALUE:
        return "target_value";
    case RUNTIME_ABI_ARG_MEMBER_SYMBOL:
        return "member_symbol";
    case RUNTIME_ABI_ARG_INDEX_VALUE:
        return "index_value";
    case RUNTIME_ABI_ARG_ELEMENT_COUNT:
        return "element_count";
    case RUNTIME_ABI_ARG_ELEMENT_PACK:
        return "element_pack";
    case RUNTIME_ABI_ARG_ELEMENT_TYPE_TAG:
        return "element_type_tag";
    case RUNTIME_ABI_ARG_TEMPLATE_PART_COUNT:
        return "part_count";
    case RUNTIME_ABI_ARG_TEMPLATE_PART_PACK:
        return "part_pack";
    case RUNTIME_ABI_ARG_STORE_VALUE:
        return "store_value";
    case RUNTIME_ABI_ARG_THROW_VALUE:
        return "throw_value";
    case RUNTIME_ABI_ARG_SOURCE_VALUE:
        return "source_value";
    case RUNTIME_ABI_ARG_TARGET_TYPE_TAG:
        return "target_type_tag";
    case RUNTIME_ABI_ARG_SOURCE_TYPE_TAG:
        return "source_type_tag";
    case RUNTIME_ABI_ARG_TYPE_DESCRIPTOR:
        return "type_descriptor";
    case RUNTIME_ABI_ARG_VARIANT_TAG:
        return "variant_tag";
    case RUNTIME_ABI_ARG_PAYLOAD_VALUE:
        return "payload_value";
    case RUNTIME_ABI_ARG_EXPECTED_TAG:
        return "expected_tag";
    case RUNTIME_ABI_ARG_ELEMENT_TAG_PACK:
        return "element_tag_pack";
    case RUNTIME_ABI_ARG_THREAD_VALUE:
        return "thread_value";
    case RUNTIME_ABI_ARG_MUTEX_VALUE:
        return "mutex_value";
    case RUNTIME_ABI_ARG_FUTURE_VALUE:
        return "future_value";
    case RUNTIME_ABI_ARG_ATOMIC_VALUE:
        return "atomic_value";
    case RUNTIME_ABI_ARG_ATOMIC_NEW_VALUE:
        return "atomic_new_value";
    case RUNTIME_ABI_ARG_TYPE_TEXT:
        return "type_text";
    case RUNTIME_ABI_ARG_LEFT_VALUE:
        return "left_value";
    case RUNTIME_ABI_ARG_LEFT_TYPE_TEXT:
        return "left_type_text";
    case RUNTIME_ABI_ARG_RIGHT_VALUE:
        return "right_value";
    case RUNTIME_ABI_ARG_RIGHT_TYPE_TEXT:
        return "right_type_text";
    }

    return "unknown";
}

const char *runtime_abi_pack_kind_name(RuntimeAbiPackKind kind) {
    switch (kind) {
    case RUNTIME_ABI_PACK_NONE:
        return "none";
    case RUNTIME_ABI_PACK_VALUE_WORDS:
        return "value-word";
    case RUNTIME_ABI_PACK_TEMPLATE_PARTS:
        return "template-part(tag,payload)";
    }

    return "unknown";
}

const char *runtime_abi_return_kind_name(RuntimeAbiReturnKind kind) {
    switch (kind) {
    case RUNTIME_ABI_RETURN_VALUE:
        return codegen_register_name(CODEGEN_REG_RAX);
    case RUNTIME_ABI_RETURN_VOID:
        return "void";
    case RUNTIME_ABI_RETURN_NORETURN:
        return "noreturn";
    }

    return "unknown";
}

bool runtime_abi_format_type_tag(CheckedType type, char *buffer, size_t buffer_size) {
    char type_name[64];

    if (!buffer || buffer_size == 0 || !checked_type_to_string(type, type_name, sizeof(type_name))) {
        return false;
    }

    return snprintf(buffer, buffer_size, "type(%s)", type_name) >= 0;
}

/* A primitive's runtime tag name is its spelling in types.def. */
static const char *runtime_abi_primitive_value_type_name(AstPrimitiveType primitive) {
    return ast_primitive_type_name(primitive);
}

const char *runtime_abi_value_type_name(CheckedType type) {
    switch (type.kind) {
    case CHECKED_TYPE_VALUE:
        if (type.array_depth > 0) {
            return "array";
        }
        return runtime_abi_primitive_value_type_name(type.primitive);
    case CHECKED_TYPE_FUNCTION:
        return "closure";
    case CHECKED_TYPE_VOID:
        return "void";
    case CHECKED_TYPE_NAMED:
        if (type.name && type.array_depth == 0) {
            /* Raw addresses: numbers, never runtime objects. */
            if (strcmp(type.name, "ptr") == 0 || strcmp(type.name, "mmio") == 0) {
                return "uint64";
            }
            if (strcmp(type.name, "arr") == 0) {
                return "hetero_array";
            }
            /* A `num` is whichever integer was passed, widened to 64 bits:
             * a plain number, never a boxed or heap value. */
            if (calynda_builtin_is_constraint_type(type.name)) {
                return "int64";
            }
        }
        return "external";
    case CHECKED_TYPE_INVALID:
    case CHECKED_TYPE_NULL:
    case CHECKED_TYPE_EXTERNAL:
    case CHECKED_TYPE_TYPE_PARAM:
        return "external";
    }
    return "external";
}

bool runtime_abi_format_value_type_tag(CheckedType type, char *buffer, size_t buffer_size) {
    if (!buffer || buffer_size == 0) {
        return false;
    }
    return snprintf(buffer, buffer_size, "type(%s)", runtime_abi_value_type_name(type)) >= 0;
}
