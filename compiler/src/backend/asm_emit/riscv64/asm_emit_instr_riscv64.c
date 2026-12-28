#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

/* Forward declarations for helpers in other riscv64 files. */
int ae_rv64_preserve_index(const char *reg_name);
bool ae_rv64_emit_mov(FILE *out, AsmOperand *dest, AsmOperand *src);
bool ae_rv64_emit_alu3(FILE *out, const char *mnemonic,
                       AsmOperand *dest, AsmOperand *src1, AsmOperand *src2);
bool ae_rv64_emit_two_op(FILE *out, const char *mnemonic, AsmOperand *left,
                         AsmOperand *right, AsmEmitContext *context,
                         const MachineUnit *unit, const AsmUnitLayout *layout);

/* ---- RV64 mnemonic remapping from ARM64-style text ---- */
static const char *ae_rv64_remap_mnemonic(const char *m) {
    if (strcmp(m, "orr") == 0) return "or";
    if (strcmp(m, "eor") == 0) return "xor";
    if (strcmp(m, "lsl") == 0) return "sll";
    if (strcmp(m, "lsr") == 0) return "srl";
    if (strcmp(m, "asr") == 0) return "sra";
    if (strcmp(m, "sdiv") == 0) return "div";
    if (strcmp(m, "udiv") == 0) return "divu";
    return m;
}

/* ------------------------------------------------------------------ */
/*  RV64 instruction emission                                          */
/* ------------------------------------------------------------------ */

bool ae_emit_machine_instruction_riscv64(AsmEmitContext *context,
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

    if (!ae_check_opcode_role("riscv64", ae_riscv64_opcode_role(opcode), instruction)) {
        return false;
    }
    (void)unit_index; (void)block_index; (void)instruction_index;
    memset(&left, 0, sizeof(left));
    memset(&right, 0, sizeof(right));
    memset(&third, 0, sizeof(third));

    frame_size = (layout->saved_reg_words + layout->total_local_words) * 8;

    /* Skip prologue instructions (emitted by ae_emit_unit_text). */
    if (strcmp(instruction_text, "push s0") == 0 ||
        strcmp(instruction_text, "mov s0, sp") == 0 ||
        strcmp(instruction_text, "push t0") == 0 ||
        strcmp(instruction_text, "push s1") == 0 ||
        ae_starts_with(instruction_text, "sub sp, ") ||
        ae_starts_with(instruction_text, "add sp, ") ||
        strcmp(instruction_text, "pop t0") == 0 ||
        strcmp(instruction_text, "pop s1") == 0 ||
        strcmp(instruction_text, "pop s0") == 0) {
        return true;
    }

    /* Caller-saved register preserve: push tN → sd tN, -offset(s0) */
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
        float_ok = ae_emit_float_instruction_riscv64(out, float_op, float_register,
                                                float_operand_text ? &left : NULL);
        ae_free_operand(&left);
        return float_ok;
    }

    /* Caller-saved registers are kept in the frame around a call. */
    if ((opcode == MACHINE_OP_PUSH || opcode == MACHINE_OP_POP) &&
        operand_count == 1 && operands[0].kind == MACHINE_OPERAND_REGISTER) {
        const char *reg = operands[0].text;
        int pi = ae_rv64_preserve_index(reg);

        if (pi >= 0) {
            char *slot = ae_copy_format("-%zu(s0)",
                                        ae_call_preserve_offset(layout, unit, (size_t)pi));

            if (!slot) {
                return false;
            }
            ok = opcode == MACHINE_OP_PUSH ? ae_rv64_emit_store(out, reg, slot)
                                           : ae_rv64_emit_load(out, reg, slot);
            free(slot);
            return ok;
        }
        return true;
    }

    /* ret → full epilogue */
    if (opcode == MACHINE_OP_RET) {
        if (frame_size > 0 && !ae_rv64_emit_stack_adjust(out, (long long)frame_size))
            return false;
        return ae_emit_line(out, "    ld t0, -24(s0)\n    ld s1, -32(s0)\n"
                       "    ld s0, 0(sp)\n    ld ra, 8(sp)\n"
                       "    addi sp, sp, 16\n    ret\n");
    }

    if (operand_count == 0) {
        goto fail;
    }

    /* Call / jump instructions (single label operand) */
    if (opcode == MACHINE_OP_CALL || opcode == MACHINE_OP_J) {
        if (!ae_translate_machine_operand(context, unit, layout, &operands[0], false, &left)) {
            goto fail;
        }
        ok = ae_emit_line(out, "    %s %s\n", mnemonic, left.text);
        goto cleanup;
    }

    /* bne cond, zero, label — three-operand branch */
    if (opcode == MACHINE_OP_BNE) {
        if (operand_count != 3 || operands[1].kind != MACHINE_OPERAND_REGISTER ||
            !ae_translate_machine_operand(context, unit, layout, &operands[0], false, &left) ||
            !ae_translate_machine_operand(context, unit, layout, &operands[2], false, &third)) {
            goto fail;
        }
        /* The condition must be in a register. */
        if (left.kind == ASM_OPERAND_REGISTER) {
            ok = ae_emit_line(out, "    %s %s, %s, %s\n",
                              mnemonic, left.text, operands[1].text, third.text);
        } else {
            AsmOperand scratch;

            memset(&scratch, 0, sizeof(scratch));
            scratch.kind = ASM_OPERAND_REGISTER;
            scratch.text = (char *)"t0";
            ok = ae_rv64_emit_mov(out, &scratch, &left) &&
                 ae_emit_line(out, "    %s t0, %s, %s\n",
                              mnemonic, operands[1].text, third.text);
        }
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
                ae_set_error("the riscv64 backend can only wrap an integer held in a register (in '%s')",
                             instruction_text);
                goto fail;
            }
            if (extend_signed && extend_bits == 32) {
                ok = ae_emit_line(out, "    sext.w %s, %s\n", left.text, left.text);
            } else if (!extend_signed && extend_bits == 8) {
                ok = ae_emit_line(out, "    andi %s, %s, 255\n", left.text, left.text);
            } else {
                ok = ae_emit_line(out, "    slli %s, %s, %d\n", left.text, left.text,
                                  64 - extend_bits) &&
                     ae_emit_line(out, "    %s %s, %s, %d\n", extend_signed ? "srai" : "srli",
                                  left.text, left.text, 64 - extend_bits);
            }
            goto cleanup;
        }
    }

    if (opcode == MACHINE_OP_DIVCHECK) {
        size_t label_id = context->next_label_id++;
        const char *reg = "t0";

        if (!ae_translate_machine_operand(context, unit, layout, &operands[0], false, &left)) {
            goto fail;
        }
        if (left.kind == ASM_OPERAND_REGISTER) {
            reg = left.text;
            ok = true;
        } else {
            AsmOperand scratch;

            memset(&scratch, 0, sizeof(scratch));
            scratch.kind = ASM_OPERAND_REGISTER;
            scratch.text = (char *)"t0";
            ok = ae_rv64_emit_mov(out, &scratch, &left);
        }
        ok = ok &&
             ae_emit_line(out, "    bnez %s, .Lcalynda_divok_%zu\n", reg, label_id) &&
             ae_emit_line(out, "    call __calynda_rt_division_by_zero\n") &&
             ae_emit_line(out, ".Lcalynda_divok_%zu:\n", label_id);
        goto cleanup;
    }

    /* Single-operand instruction */
    if (operand_count == 1) {
        ae_set_error("the riscv64 backend has no encoding for instruction '%s'", instruction_text);
        goto fail;
    }
    if (operand_count > 3) {
        goto fail;
    }

    /* Translate first two operands */
    if (!ae_translate_machine_operand(context, unit, layout, &operands[0], true, &left) ||
        !ae_translate_machine_operand(context, unit, layout, &operands[1], false, &right)) {
        goto fail;
    }

    /* ---- Two-operand instructions ---- */
    if (operand_count == 2) {
        ok = ae_rv64_emit_two_op(out, mnemonic, &left, &right,
                                 context, unit, layout);
        goto cleanup;
    }

    /* Translate third operand */
    if (!ae_translate_machine_operand(context, unit, layout, &operands[2], false, &third)) {
        goto fail;
    }

    /* Remap ARM64-style mnemonics to RV64 equivalents */
    {
        const char *rv_mnemonic = ae_rv64_remap_mnemonic(mnemonic);

        /* ---- Three-operand ALU instructions ---- */
        if (strcmp(rv_mnemonic, "add") == 0 || strcmp(rv_mnemonic, "sub") == 0 ||
            strcmp(rv_mnemonic, "mul") == 0 || strcmp(rv_mnemonic, "and") == 0 ||
            strcmp(rv_mnemonic, "or") == 0  || strcmp(rv_mnemonic, "xor") == 0 ||
            strcmp(rv_mnemonic, "sll") == 0 || strcmp(rv_mnemonic, "srl") == 0 ||
            strcmp(rv_mnemonic, "sra") == 0 || strcmp(rv_mnemonic, "div") == 0 ||
            strcmp(rv_mnemonic, "divu") == 0|| strcmp(rv_mnemonic, "rem") == 0 ||
            strcmp(rv_mnemonic, "remu") == 0|| strcmp(rv_mnemonic, "slt") == 0 ||
            strcmp(rv_mnemonic, "sltu") == 0) {
            ok = ae_rv64_emit_alu3(out, rv_mnemonic, &left, &right, &third);
            goto cleanup;
        }

        /* Fallback: emit as-is with remapped mnemonic */
        ok = ae_emit_line(out, "    %s %s, %s, %s\n",
                          rv_mnemonic, left.text, right.text, third.text);
    }
    goto cleanup;

fail:
    ae_set_error("the riscv64 backend could not encode instruction '%s'", instruction_text);
    ok = false;
cleanup:
    ae_free_operand(&left);
    ae_free_operand(&right);
    ae_free_operand(&third);
    return ok;
}
