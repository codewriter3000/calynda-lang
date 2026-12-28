#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

/* Forward declarations for helpers in other aarch64 files. */
int ae_arm64_preserve_index(const char *reg_name);
bool ae_arm64_emit_mov(FILE *out, AsmOperand *dest, AsmOperand *src);
bool ae_arm64_emit_alu3(FILE *out, const char *mnemonic,
                        AsmOperand *dest, AsmOperand *src1, AsmOperand *src2);
bool ae_arm64_emit_two_op(FILE *out, const char *mnemonic, AsmOperand *left,
                          AsmOperand *right, AsmEmitContext *context,
                          const MachineUnit *unit, const AsmUnitLayout *layout);

/* ------------------------------------------------------------------ */
/*  AArch64 instruction emission                                       */
/* ------------------------------------------------------------------ */

bool ae_emit_machine_instruction_aarch64(AsmEmitContext *context,
                                         FILE *out,
                                         const MachineUnit *unit,
                                         const AsmUnitLayout *layout,
                                         size_t unit_index,
                                         size_t block_index,
                                         size_t instruction_index,
                                         const MachineInstruction *instruction) {
    const char *instruction_text = instruction->text;
    MachineOpcode opcode = instruction->opcode;
    const char *mnemonic = machine_opcode_name(opcode);
    const MachineOperand *operands = instruction->operands;
    size_t operand_count = instruction->operand_count;
    AsmOperand left, right, third;
    bool ok = false;
    size_t frame_size;

    if (!ae_check_opcode_role("aarch64", ae_aarch64_opcode_role(opcode), instruction)) {
        return false;
    }
    (void)unit_index;
    (void)block_index;
    (void)instruction_index;

    memset(&left, 0, sizeof(left));
    memset(&right, 0, sizeof(right));
    memset(&third, 0, sizeof(third));

    frame_size = (layout->saved_reg_words + layout->total_local_words) * 8;

    /*
     * Skip prologue instructions — these are emitted by ae_emit_unit_text
     * in asm_emit_sections.c.
     */
    if (strcmp(instruction_text, "push x29") == 0 ||
        strcmp(instruction_text, "mov x29, sp") == 0 ||
        strcmp(instruction_text, "push x16") == 0 ||
        ae_starts_with(instruction_text, "sub sp, ") ||
        ae_starts_with(instruction_text, "add sp, ") ||
        strcmp(instruction_text, "pop x16") == 0 ||
        strcmp(instruction_text, "pop x29") == 0) {
        return true;
    }

    /*
     * Caller-saved register preserve: push xN → str xN, [x29, #-offset]
     * (same as x86_64 converts push r10/r11 to frame-relative stores)
     */
    if (ae_starts_with(instruction_text, "fp.")) {
        AeFloatOp float_op;
        int float_register;
        const char *float_operand_text;
        bool float_ok;

        if (!ae_parse_float_instruction(instruction_text, &float_op, &float_register,
                                        &float_operand_text)) {
            return false;
        }
        if (float_operand_text &&
            !ae_translate_machine_operand(context, unit, layout, &instruction->operands[0],
                                          float_op == AE_FP_STORE || float_op >= AE_FP_EQ,
                                          &left)) {
            return false;
        }
        float_ok = ae_emit_float_instruction_aarch64(out, float_op, float_register,
                                                float_operand_text ? &left : NULL);
        ae_free_operand(&left);
        return float_ok;
    }

    /* Caller-saved registers are kept in the frame around a call. */
    if ((opcode == MACHINE_OP_PUSH || opcode == MACHINE_OP_POP) &&
        operand_count == 1 && operands[0].kind == MACHINE_OPERAND_REGISTER) {
        const char *reg = operands[0].text;
        int pi = ae_arm64_preserve_index(reg);

        if (pi >= 0) {
            return ae_arm64_emit_frame_mem(out, opcode == MACHINE_OP_PUSH ? "str" : "ldr", reg,
                                           ae_call_preserve_offset(layout, unit, (size_t)pi));
        }
        return true;
    }

    /* ret → full epilogue */
    if (opcode == MACHINE_OP_RET) {
        if (!ae_arm64_emit_adjust_sp(out, "add", frame_size)) {
            return false;
        }
        return ae_emit_line(out, "    ldp x29, x30, [sp], #16\n") &&
               ae_emit_line(out, "    ret\n");
    }

    if (operand_count == 0) {
        goto fail;
    }

    /* Branch / call instructions (single label operand) */
    if (opcode == MACHINE_OP_BL || opcode == MACHINE_OP_B ||
        opcode == MACHINE_OP_B_NE) {
        if (!ae_translate_machine_operand(context, unit, layout, &operands[0], false, &left)) {
            goto fail;
        }
        ok = ae_emit_line(out, "    %s %s\n", mnemonic, left.text);
        goto cleanup;
    }

    {
        bool extend_signed = false;
        int extend_bits = 0;

        if (ae_parse_extend_mnemonic(mnemonic, &extend_signed, &extend_bits)) {
            if (!ae_translate_machine_operand(context, unit, layout, &operands[0],
                                              false, &left)) {
                goto fail;
            }
            if (left.kind != ASM_OPERAND_REGISTER) {
                ae_set_error("the aarch64 backend can only wrap an integer held in a register (in '%s')",
                             instruction_text);
                goto fail;
            }
            ok = ae_emit_line(out, "    %s %s, %s, #0, #%d\n",
                              extend_signed ? "sbfx" : "ubfx",
                              left.text, left.text, extend_bits);
            goto cleanup;
        }
    }

    if (opcode == MACHINE_OP_DIVCHECK) {
        if (!ae_translate_machine_operand(context, unit, layout, &operands[0], false, &left)) {
            goto fail;
        }
        ok = ae_arm64_emit_divcheck(out, &left, context->next_label_id++);
        goto cleanup;
    }

    /* Single-operand instruction (rare on ARM64) */
    if (operand_count == 1) {
        ae_set_error("the aarch64 backend has no encoding for instruction '%s'", instruction_text);
        goto fail;
    }

    /* cset Xd, cc: the second field is a condition code, not a value. */
    if (opcode == MACHINE_OP_CSET && operand_count == 2) {
        const char *condition = operands[1].text;

        if (!ae_translate_machine_operand(context, unit, layout, &operands[0], true, &left)) {
            goto fail;
        }
        if (left.kind == ASM_OPERAND_REGISTER) {
            ok = ae_emit_line(out, "    cset %s, %s\n", left.text, condition);
        } else if (left.kind == ASM_OPERAND_MEMORY) {
            ok = ae_emit_line(out, "    cset x16, %s\n", condition) &&
                 ae_arm64_emit_mem(out, "str", "x16", left.text);
        } else {
            ae_set_error("the aarch64 backend cannot store a comparison result (in '%s')",
                         instruction_text);
        }
        goto cleanup;
    }

    /* Translate first two operands */
    if (!ae_translate_machine_operand(context, unit, layout, &operands[0], true, &left) ||
        !ae_translate_machine_operand(context, unit, layout, &operands[1], false, &right)) {
        goto fail;
    }

    /* ---- Two-operand instructions ---- */
    if (operand_count == 2) {
        ok = ae_arm64_emit_two_op(out, mnemonic, &left, &right,
                                  context, unit, layout);
        goto cleanup;
    }

    /* Translate third operand */
    if (!ae_translate_machine_operand(context, unit, layout, &operands[2], false, &third)) {
        goto fail;
    }

    /* msub Rd, Rm, Rn, Ra: four operands */
    if (opcode == MACHINE_OP_MSUB) {
        AsmOperand fourth;

        memset(&fourth, 0, sizeof(fourth));
        ok = operand_count == 4 &&
             ae_translate_machine_operand(context, unit, layout, &operands[3], false, &fourth) &&
             ae_arm64_emit_msub(out, &left, &right, &third, &fourth);
        ae_free_operand(&fourth);
        if (!ok) {
            goto fail;
        }
        goto cleanup;
    }

    /* ---- Three-operand ALU instructions ---- */
    if (operand_count == 3 &&
        (opcode == MACHINE_OP_ADD || opcode == MACHINE_OP_SUB ||
         opcode == MACHINE_OP_MUL || opcode == MACHINE_OP_AND ||
         opcode == MACHINE_OP_ORR || opcode == MACHINE_OP_EOR ||
         opcode == MACHINE_OP_LSL || opcode == MACHINE_OP_LSR ||
         opcode == MACHINE_OP_ASR || opcode == MACHINE_OP_UDIV ||
         opcode == MACHINE_OP_SDIV)) {
        ok = ae_arm64_emit_alu3(out, mnemonic, &left, &right, &third);
        goto cleanup;
    }

    ae_set_error("the aarch64 backend has no encoding for instruction '%s'", instruction_text);
    goto fail;

fail:
    ae_set_error("the aarch64 backend could not encode instruction '%s'", instruction_text);
    ok = false;
cleanup:
    ae_free_operand(&left);
    ae_free_operand(&right);
    ae_free_operand(&third);
    return ok;
}
