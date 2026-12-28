#include "machine_internal.h"

#include <stdlib.h>

bool mc_emit_unary(MachineBuildContext *context,
                   const LirUnit *lir_unit,
                   const CodegenUnit *codegen_unit,
                   const LirInstruction *instruction,
                   MachineBlock *block) {
    char *operand = NULL;
    const CodegenVRegAllocation *allocation;
    const TargetDescriptor *td = mc_target(context);
    const char *work_reg;
    bool is_arm64 = mc_is_aarch64(context);
    bool is_riscv64 = mc_is_riscv64(context);
    bool ok = false;

    if (!mc_format_operand(td, lir_unit, codegen_unit, instruction->as.unary.operand, &operand)) {
        goto cleanup;
    }
    if (instruction->as.unary.dest_vreg >= codegen_unit->vreg_count) {
        mc_set_error(context,
                     (AstSourceSpan){0},
                     NULL,
                     "Machine emission missing unary destination virtual register %zu.",
                     instruction->as.unary.dest_vreg);
        goto cleanup;
    }

    allocation = &codegen_unit->vreg_allocations[instruction->as.unary.dest_vreg];
    work_reg = allocation->location.kind == CODEGEN_VREG_REGISTER
        ? target_register_name(td, allocation->location.as.reg)
        : td->work_register.name;

    if (mc_type_is_float(instruction->as.unary.operand.type)) {
        CheckedType operand_type = instruction->as.unary.operand.type;

        ok = mc_emit_float_operand(context, block, 0, operand, operand_type);
        switch (instruction->as.unary.operator) {
        case AST_UNARY_OP_PLUS:
            break;
        case AST_UNARY_OP_NEGATE:
            ok = ok && mc_append_line(context, block, "fp.neg");
            break;
        case AST_UNARY_OP_PRE_INCREMENT:
        case AST_UNARY_OP_PRE_DECREMENT:
            ok = ok && mc_append_line(context, block, "fp.conv1_s int64(1)") &&
                 mc_append_line(context, block,
                                instruction->as.unary.operator == AST_UNARY_OP_PRE_INCREMENT
                                    ? "fp.add" : "fp.sub");
            break;
        default:
            mc_set_error(context,
                         (AstSourceSpan){0},
                         NULL,
                         "This operator is not defined for floating-point values.");
            ok = false;
            break;
        }
        ok = ok && mc_emit_float_result(context, block, work_reg, operand_type) &&
             mc_emit_store_vreg(context, codegen_unit, instruction->as.unary.dest_vreg,
                                block, work_reg);
        goto cleanup;
    }

    ok = mc_append_line(context, block, "mov %s, %s", work_reg, operand);
    if (!ok) {
        goto cleanup;
    }

    if (is_arm64 || is_riscv64) {
        switch (instruction->as.unary.operator) {
        case AST_UNARY_OP_PLUS:
            break;
        case AST_UNARY_OP_NEGATE:
            ok = mc_append_line(context, block, "neg %s, %s", work_reg, work_reg);
            break;
        case AST_UNARY_OP_BITWISE_NOT:
            ok = mc_append_line(context, block, "mvn %s, %s", work_reg, work_reg);
            break;
        case AST_UNARY_OP_LOGICAL_NOT:
            if (is_riscv64)
                ok = mc_append_line(context, block, "seqz %s, %s", work_reg, work_reg);
            else
                ok = mc_append_line(context, block, "cmp %s, bool(false)", work_reg) &&
                     mc_append_line(context, block, "cset %s, eq", work_reg);
            break;
        case AST_UNARY_OP_PRE_INCREMENT:
            if (is_riscv64)
                ok = mc_append_line(context, block, "addi %s, %s, 1", work_reg, work_reg);
            else
                ok = mc_append_line(context, block, "add %s, %s, i64(1)", work_reg, work_reg);
            break;
        case AST_UNARY_OP_PRE_DECREMENT:
            if (is_riscv64)
                ok = mc_append_line(context, block, "addi %s, %s, -1", work_reg, work_reg);
            else
                ok = mc_append_line(context, block, "sub %s, %s, i64(1)", work_reg, work_reg);
            break;
        case AST_UNARY_OP_DEREF:
        case AST_UNARY_OP_ADDRESS_OF:
            break;
        }
    } else {
        switch (instruction->as.unary.operator) {
        case AST_UNARY_OP_PLUS:
            break;
        case AST_UNARY_OP_NEGATE:
            ok = mc_append_line(context, block, "neg %s", work_reg);
            break;
        case AST_UNARY_OP_BITWISE_NOT:
            ok = mc_append_line(context, block, "not %s", work_reg);
            break;
        case AST_UNARY_OP_LOGICAL_NOT:
            ok = mc_append_line(context, block, "cmp %s, bool(false)", work_reg) &&
                 mc_append_line(context, block, "sete %s", work_reg);
            break;
        case AST_UNARY_OP_PRE_INCREMENT:
            ok = mc_append_line(context, block, "inc %s", work_reg);
            break;
        case AST_UNARY_OP_PRE_DECREMENT:
            ok = mc_append_line(context, block, "dec %s", work_reg);
            break;
        case AST_UNARY_OP_DEREF:
        case AST_UNARY_OP_ADDRESS_OF:
            break;
        }
    }

    if (ok && instruction->as.unary.operator != AST_UNARY_OP_LOGICAL_NOT &&
        instruction->as.unary.operator != AST_UNARY_OP_PLUS) {
        ok = mc_emit_integer_wrap(context, block, work_reg,
                                  instruction->as.unary.result_type);
    }

    if (ok) {
        ok = mc_emit_store_vreg(context,
                                codegen_unit,
                                instruction->as.unary.dest_vreg,
                                block,
                                work_reg);
    }

cleanup:
    free(operand);
    return ok;
}

static bool mc_type_is_bool(CheckedType type) {
    return type.kind == CHECKED_TYPE_VALUE && type.array_depth == 0 &&
           type.primitive == AST_PRIMITIVE_BOOL;
}

static bool mc_checked_types_same_scalar(CheckedType left, CheckedType right) {
    return left.kind == CHECKED_TYPE_VALUE && right.kind == CHECKED_TYPE_VALUE &&
           left.array_depth == 0 && right.array_depth == 0 &&
           left.primitive == right.primitive;
}

/*
 * A direct scalar cast. Casting to a narrower integer wraps the value to
 * that width (int8(300) is 44), and casting to bool yields exactly 0 or 1.
 * Other casts keep the word as it is.
 */
bool mc_emit_cast(MachineBuildContext *context,
                  const LirUnit *lir_unit,
                  const CodegenUnit *codegen_unit,
                  const LirInstruction *instruction,
                  MachineBlock *block) {
    const TargetDescriptor *td = mc_target(context);
    CheckedType target_type = instruction->as.cast.target_type;
    CheckedType source_type = instruction->as.cast.operand.type;
    const CodegenVRegAllocation *allocation;
    const char *work_reg;
    char *operand = NULL;
    bool to_bool;
    bool ok = false;

    if (!mc_format_operand(td, lir_unit, codegen_unit, instruction->as.cast.operand, &operand)) {
        goto cleanup;
    }
    to_bool = mc_type_is_bool(target_type) && !mc_type_is_bool(source_type);

    /* Casts into, out of and between the floating-point types. */
    if ((mc_type_is_float(target_type) || mc_type_is_float(source_type)) &&
        !mc_checked_types_same_scalar(target_type, source_type) &&
        !(mc_type_is_float(source_type) && mc_type_is_float(target_type) &&
          !mc_type_is_float32(target_type)) &&
        instruction->as.cast.dest_vreg < codegen_unit->vreg_count) {
        allocation = &codegen_unit->vreg_allocations[instruction->as.cast.dest_vreg];
        work_reg = allocation->location.kind == CODEGEN_VREG_REGISTER
            ? target_register_name(td, allocation->location.as.reg)
            : td->work_register.name;

        ok = mc_emit_float_operand(context, block, 0, operand, source_type);
        if (ok && to_bool) {
            /* Only zero is false. NaN is not equal to zero, so it is true. */
            ok = mc_append_line(context, block, "fp.conv1_s int64(0)") &&
                 mc_append_line(context, block, "fp.ne %s", work_reg);
        } else if (ok) {
            ok = mc_emit_float_result(context, block, work_reg, target_type);
        }
        if (ok) {
            ok = mc_emit_store_vreg(context, codegen_unit, instruction->as.cast.dest_vreg,
                                    block, work_reg);
        }
        goto cleanup;
    }

    if (mc_checked_types_same_scalar(target_type, source_type) ||
        (!to_bool && !mc_integer_extend_kind(target_type)) ||
        instruction->as.cast.dest_vreg >= codegen_unit->vreg_count) {
        ok = mc_emit_store_vreg(context,
                                codegen_unit,
                                instruction->as.cast.dest_vreg,
                                block,
                                operand);
        goto cleanup;
    }

    allocation = &codegen_unit->vreg_allocations[instruction->as.cast.dest_vreg];
    work_reg = allocation->location.kind == CODEGEN_VREG_REGISTER
        ? target_register_name(td, allocation->location.as.reg)
        : td->work_register.name;

    ok = mc_append_line(context, block, "mov %s, %s", work_reg, operand);
    if (ok && to_bool) {
        if (mc_is_riscv64(context)) {
            ok = mc_append_line(context, block, "snez %s, %s", work_reg, work_reg);
        } else if (mc_is_aarch64(context)) {
            ok = mc_append_line(context, block, "cmp %s, bool(false)", work_reg) &&
                 mc_append_line(context, block, "cset %s, ne", work_reg);
        } else {
            ok = mc_append_line(context, block, "cmp %s, bool(false)", work_reg) &&
                 mc_append_line(context, block, "setne %s", work_reg);
        }
    } else if (ok) {
        ok = mc_emit_integer_wrap(context, block, work_reg, target_type);
    }
    if (ok) {
        ok = mc_emit_store_vreg(context,
                                codegen_unit,
                                instruction->as.cast.dest_vreg,
                                block,
                                work_reg);
    }

cleanup:
    free(operand);
    return ok;
}
