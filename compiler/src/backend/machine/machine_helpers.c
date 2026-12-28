#include "machine_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool mc_source_span_is_valid(AstSourceSpan span) {
    return span.start_line > 0 && span.start_column > 0;
}

void mc_set_error(MachineBuildContext *context,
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
    if (related_span && mc_source_span_is_valid(*related_span)) {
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

void mc_block_free(MachineBlock *block) {
    size_t i;

    if (!block) {
        return;
    }

    free(block->label);
    for (i = 0; i < block->instruction_count; i++) {
        machine_operands_free(block->instructions[i].operands,
                              block->instructions[i].operand_count);
        free(block->instructions[i].text);
    }
    free(block->instructions);
    memset(block, 0, sizeof(*block));
}

void mc_unit_free(MachineUnit *unit) {
    size_t i;

    if (!unit) {
        return;
    }

    free(unit->name);
    for (i = 0; i < unit->frame_slot_count; i++) {
        free(unit->frame_slots[i].name);
    }
    free(unit->frame_slots);
    for (i = 0; i < unit->block_count; i++) {
        mc_block_free(&unit->blocks[i]);
    }
    free(unit->blocks);
    free(unit->asm_body);
    free(unit->parameter_types);
    memset(unit, 0, sizeof(*unit));
}

char *mc_copy_format(const char *format, ...) {
    va_list args;
    va_list args_copy;
    int needed;
    char *buffer;

    if (!format) {
        return NULL;
    }

    va_start(args, format);
    va_copy(args_copy, args);
    needed = vsnprintf(NULL, 0, format, args_copy);
    va_end(args_copy);
    if (needed < 0) {
        va_end(args);
        return NULL;
    }

    buffer = malloc((size_t)needed + 1);
    if (!buffer) {
        va_end(args);
        return NULL;
    }

    vsnprintf(buffer, (size_t)needed + 1, format, args);
    va_end(args);
    return buffer;
}

static const char *const MACHINE_OPCODE_NAMES[MACHINE_OPCODE_COUNT] = {
#define MACHINE_OPCODE(id, text) text,
#include "machine_opcodes.def"
#undef MACHINE_OPCODE
};

const char *machine_opcode_name(MachineOpcode opcode) {
    return (unsigned)opcode < MACHINE_OPCODE_COUNT ? MACHINE_OPCODE_NAMES[opcode] : "?";
}

bool machine_opcode_from_name(const char *mnemonic, size_t length, MachineOpcode *opcode) {
    size_t index;

    for (index = 0; index < MACHINE_OPCODE_COUNT; index++) {
        if (strlen(MACHINE_OPCODE_NAMES[index]) == length &&
            strncmp(MACHINE_OPCODE_NAMES[index], mnemonic, length) == 0) {
            *opcode = (MachineOpcode)index;
            return true;
        }
    }
    return false;
}

bool mc_append_line(MachineBuildContext *context,
                    MachineBlock *block,
                    const char *format,
                    ...) {
    va_list args;
    va_list args_copy;
    int needed;
    char *buffer;

    if (!block || !format) {
        return false;
    }

    if (!calynda_reserve_items((void **)&block->instructions,
                          &block->instruction_capacity,
                          block->instruction_count + 1,
                          sizeof(*block->instructions))) {
        mc_set_error(context,
                     (AstSourceSpan){0},
                     NULL,
                     "Out of memory while appending machine instructions.");
        return false;
    }

    va_start(args, format);
    va_copy(args_copy, args);
    needed = vsnprintf(NULL, 0, format, args_copy);
    va_end(args_copy);
    if (needed < 0) {
        va_end(args);
        mc_set_error(context,
                     (AstSourceSpan){0},
                     NULL,
                     "Failed to format a machine instruction.");
        return false;
    }

    buffer = malloc((size_t)needed + 1);
    if (!buffer) {
        va_end(args);
        mc_set_error(context,
                     (AstSourceSpan){0},
                     NULL,
                     "Out of memory while formatting a machine instruction.");
        return false;
    }
    vsnprintf(buffer, (size_t)needed + 1, format, args);
    va_end(args);

    /* An instruction is its opcode plus operands; one whose mnemonic is not
     * in machine_opcodes.def is a bug in this layer, caught here rather than
     * as text the assembler rejects. */
    if (!machine_opcode_from_name(buffer, strcspn(buffer, " "),
                                  &block->instructions[block->instruction_count].opcode)) {
        mc_set_error(context,
                     (AstSourceSpan){0},
                     NULL,
                     "Internal error: machine instruction '%s' has no opcode (see machine_opcodes.def).",
                     buffer);
        free(buffer);
        return false;
    }
    {
        MachineInstruction *instruction = &block->instructions[block->instruction_count];
        size_t mnemonic_length = strcspn(buffer, " ");
        char problem[160];

        if (!context ||
            !machine_parse_operands(mc_target_kind(context), instruction->opcode,
                                    buffer + mnemonic_length,
                                    &instruction->operands, &instruction->operand_count,
                                    problem, sizeof(problem))) {
            mc_set_error(context,
                         (AstSourceSpan){0},
                         NULL,
                         "Internal error: machine instruction '%s' is malformed: %s.",
                         buffer, context ? problem : "no target");
            free(buffer);
            return false;
        }
        instruction->text = buffer;
    }
    block->instruction_count++;
    return true;
}

bool mc_checked_type_is_unsigned(CheckedType type) {
    if (type.kind != CHECKED_TYPE_VALUE || type.array_depth != 0) {
        return false;
    }

    switch (type.primitive) {
    case AST_PRIMITIVE_UINT8:
    case AST_PRIMITIVE_UINT16:
    case AST_PRIMITIVE_UINT32:
    case AST_PRIMITIVE_UINT64:
    case AST_PRIMITIVE_BOOL:
    case AST_PRIMITIVE_CHAR:
        return true;
    default:
        return false;
    }
}

bool mc_emit_compare_3op(MachineBuildContext *context,
                         MachineBlock *block,
                         const char *work_reg,
                         const char *left,
                         const char *right,
                         AstBinaryOperator op,
                         bool is_unsigned,
                         bool is_riscv64) {
    if (is_riscv64) {
        const char *slt_op = is_unsigned ? "sltu" : "slt";

        switch (op) {
        case AST_BINARY_OP_EQUAL:
            return mc_append_line(context, block, "sub %s, %s, %s", work_reg, left, right) &&
                   mc_append_line(context, block, "seqz %s, %s", work_reg, work_reg);
        case AST_BINARY_OP_NOT_EQUAL:
            return mc_append_line(context, block, "sub %s, %s, %s", work_reg, left, right) &&
                   mc_append_line(context, block, "snez %s, %s", work_reg, work_reg);
        case AST_BINARY_OP_LESS:
            return mc_append_line(context, block, "%s %s, %s, %s", slt_op, work_reg, left, right);
        case AST_BINARY_OP_GREATER:
            return mc_append_line(context, block, "%s %s, %s, %s", slt_op, work_reg, right, left);
        case AST_BINARY_OP_LESS_EQUAL:
            return mc_append_line(context, block, "%s %s, %s, %s", slt_op, work_reg, right, left) &&
                   mc_append_line(context, block, "xori %s, %s, 1", work_reg, work_reg);
        case AST_BINARY_OP_GREATER_EQUAL:
            return mc_append_line(context, block, "%s %s, %s, %s", slt_op, work_reg, left, right) &&
                   mc_append_line(context, block, "xori %s, %s, 1", work_reg, work_reg);
        default: return false;
        }
    }
    /* ARM64: cmp + cset */
    {
        const char *cc;

        switch (op) {
        case AST_BINARY_OP_EQUAL:         cc = "eq"; break;
        case AST_BINARY_OP_NOT_EQUAL:     cc = "ne"; break;
        case AST_BINARY_OP_LESS:          cc = is_unsigned ? "lo" : "lt"; break;
        case AST_BINARY_OP_GREATER:       cc = is_unsigned ? "hi" : "gt"; break;
        case AST_BINARY_OP_LESS_EQUAL:    cc = is_unsigned ? "ls" : "le"; break;
        case AST_BINARY_OP_GREATER_EQUAL: cc = is_unsigned ? "hs" : "ge"; break;
        default: return false;
        }
        return mc_append_line(context, block, "cmp %s, %s", left, right) &&
               mc_append_line(context, block, "cset %s, %s", work_reg, cc);
    }
}

/*
 * Every integer is held in a 64-bit word as the sign- or zero-extension of
 * its declared type. Arithmetic and casts that can leave that form end with
 * an `extend_<kind> reg` pseudo-instruction, which each emitter expands.
 * Returns NULL when the type needs no wrapping (64-bit or not an integer).
 */
const char *mc_integer_extend_kind(CheckedType type) {
    if (type.kind != CHECKED_TYPE_VALUE || type.array_depth != 0) {
        return NULL;
    }
    switch (type.primitive) {
    case AST_PRIMITIVE_INT8:   return "s8";
    case AST_PRIMITIVE_INT16:  return "s16";
    case AST_PRIMITIVE_INT32:  return "s32";
    case AST_PRIMITIVE_UINT8:  return "u8";
    case AST_PRIMITIVE_UINT16: return "u16";
    case AST_PRIMITIVE_UINT32: return "u32";
    case AST_PRIMITIVE_CHAR:   return "u32";
    default:                   return NULL;
    }
}

bool mc_emit_integer_wrap(MachineBuildContext *context,
                          MachineBlock *block,
                          const char *reg,
                          CheckedType type) {
    const char *kind = mc_integer_extend_kind(type);

    if (!kind) {
        return true;
    }
    return mc_append_line(context, block, "extend_%s %s", kind, reg);
}

/*
 * Signedness of a comparison, division or right shift. Operands of mixed
 * signedness narrower than 64 bits are both exactly representable as signed
 * 64-bit words, so the signed instruction is the correct one for them.
 */
bool mc_binary_is_unsigned(CheckedType left, CheckedType right) {
    bool left_unsigned = mc_checked_type_is_unsigned(left);
    bool right_unsigned = mc_checked_type_is_unsigned(right);

    if (left_unsigned && right_unsigned) {
        return true;
    }
    return (left.kind == CHECKED_TYPE_VALUE && left.array_depth == 0 &&
            left.primitive == AST_PRIMITIVE_UINT64) ||
           (right.kind == CHECKED_TYPE_VALUE && right.array_depth == 0 &&
            right.primitive == AST_PRIMITIVE_UINT64);
}

/* ---- Floating point --------------------------------------------------- */

bool mc_type_is_float(CheckedType type) {
    return type.kind == CHECKED_TYPE_VALUE && type.array_depth == 0 &&
           ast_primitive_is_float(type.primitive);
}

bool mc_type_is_float32(CheckedType type) {
    return mc_type_is_float(type) && type.primitive == AST_PRIMITIVE_FLOAT32;
}

static bool mc_type_is_uint64(CheckedType type) {
    return type.kind == CHECKED_TYPE_VALUE && type.array_depth == 0 &&
           type.primitive == AST_PRIMITIVE_UINT64;
}

bool mc_emit_float_operand(MachineBuildContext *context,
                           MachineBlock *block,
                           int register_index,
                           const char *operand_text,
                           CheckedType type) {
    if (mc_type_is_float(type)) {
        return mc_append_line(context, block, "fp.load%d %s", register_index, operand_text);
    }
    /* Every other integer type is held sign- or zero-extended in the word,
     * so only uint64 needs the unsigned conversion. */
    return mc_append_line(context, block, "fp.conv%d_%s %s", register_index,
                          mc_type_is_uint64(type) ? "u" : "s", operand_text);
}

bool mc_emit_float_result(MachineBuildContext *context,
                          MachineBlock *block,
                          const char *reg,
                          CheckedType result_type) {
    if (result_type.kind == CHECKED_TYPE_VALUE && result_type.array_depth == 0 &&
        !ast_primitive_is_float(result_type.primitive) &&
        result_type.primitive != AST_PRIMITIVE_STRING) {
        return mc_append_line(context, block, "fp.toint_%s %s",
                              mc_type_is_uint64(result_type) ? "u" : "s", reg) &&
               mc_emit_integer_wrap(context, block, reg, result_type);
    }
    if (mc_type_is_float32(result_type) && !mc_append_line(context, block, "fp.round32")) {
        return false;
    }
    return mc_append_line(context, block, "fp.store %s", reg);
}
