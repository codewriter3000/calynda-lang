#include "asm_emit_internal.h"
#include <stdlib.h>
#include <string.h>

bool ae_emit_machine_instruction(AsmEmitContext *context,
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
    AsmOperand left;
    AsmOperand right;
    bool ok = false;
    const char *lea_source;

    if (!ae_check_opcode_role("x86_64", ae_x86_64_opcode_role(opcode), instruction)) {
        return false;
    }
    (void)unit_index;
    (void)block_index;
    (void)instruction_index;

    memset(&left, 0, sizeof(left));
    memset(&right, 0, sizeof(right));

    if (strcmp(instruction_text, "push rbp") == 0 ||
        strcmp(instruction_text, "mov rbp, rsp") == 0 ||
        strcmp(instruction_text, "push r14") == 0 ||
        strcmp(instruction_text, "push r12") == 0 ||
        strcmp(instruction_text, "push r13") == 0 ||
        ae_starts_with(instruction_text, "sub rsp, ") ||
        ae_starts_with(instruction_text, "add rsp, ") ||
        strcmp(instruction_text, "pop r14") == 0 ||
        strcmp(instruction_text, "pop r12") == 0 ||
        strcmp(instruction_text, "pop r13") == 0 ||
        strcmp(instruction_text, "pop rbp") == 0) {
        return true;
    }
    if (strcmp(instruction_text, "push r10") == 0) {
        if (!layout->preserves_r10) {
            return true;
        }
        return ae_emit_line(out,
                         "    mov QWORD PTR [rbp - %zu], r10\n",
                         ae_call_preserve_offset(layout, unit, 0));
    }
    if (strcmp(instruction_text, "pop r10") == 0) {
        if (!layout->preserves_r10) {
            return true;
        }
        return ae_emit_line(out,
                         "    mov r10, QWORD PTR [rbp - %zu]\n",
                         ae_call_preserve_offset(layout, unit, 0));
    }
    if (strcmp(instruction_text, "push r11") == 0) {
        size_t preserve_index = layout->preserves_r10 ? 1 : 0;

        if (!layout->preserves_r11) {
            return true;
        }
        return ae_emit_line(out,
                         "    mov QWORD PTR [rbp - %zu], r11\n",
                         ae_call_preserve_offset(layout, unit, preserve_index));
    }
    if (strcmp(instruction_text, "pop r11") == 0) {
        size_t preserve_index = layout->preserves_r10 ? 1 : 0;

        if (!layout->preserves_r11) {
            return true;
        }
        return ae_emit_line(out,
                         "    mov r11, QWORD PTR [rbp - %zu]\n",
                         ae_call_preserve_offset(layout, unit, preserve_index));
    }
    if (strcmp(instruction_text, "ret") == 0) {
        if (layout->total_local_words > 0 &&
            !ae_emit_line(out, "    add rsp, %zu\n", layout->total_local_words * 8)) {
            return false;
        }
        if (layout->saves_r13 && !ae_emit_line(out, "    pop r13\n")) {
            return false;
        }
        if (layout->saves_r12 && !ae_emit_line(out, "    pop r12\n")) {
            return false;
        }
        return ae_emit_line(out, "    pop r14\n    pop rbp\n    ret\n");
    }

    if (strcmp(instruction_text, "cqo") == 0) {
        return ae_emit_line(out, "    cqo\n");
    }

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
        float_ok = ae_emit_float_instruction(context, out, float_op, float_register,
                                             float_operand_text ? &left : NULL);
        ae_free_operand(&left);
        return float_ok;
    }

    if (instruction->operand_count == 0 || instruction->operand_count > 2) {
        ae_set_error("the x86_64 backend has no encoding for instruction '%s'", instruction_text);
        return false;
    }

    if (opcode == MACHINE_OP_CALL || opcode == MACHINE_OP_JMP || opcode == MACHINE_OP_JNE) {
        if (!ae_translate_machine_operand(context, unit, layout, &instruction->operands[0],
                                          false, &left)) {
            return false;
        }
        ok = ae_emit_line(out, "    %s %s\n", mnemonic, left.text);
        goto done;
    }

    if (instruction->operand_count == 1) {
        bool extend_signed = false;
        int extend_bits = 0;

        if (!ae_translate_machine_operand(context, unit, layout, &instruction->operands[0],
                                          true, &left)) {
            return false;
        }
        if (ae_parse_extend_mnemonic(mnemonic, &extend_signed, &extend_bits)) {
            char narrow[8];
            char dword[8];

            if (left.kind != ASM_OPERAND_REGISTER ||
                !ae_x86_subregister(left.text, extend_bits, narrow, sizeof(narrow)) ||
                !ae_x86_subregister(left.text, 32, dword, sizeof(dword))) {
                ae_set_error("the x86_64 backend can only wrap an integer held in a register (in '%s')",
                             instruction_text);
            } else if (extend_signed) {
                ok = ae_emit_line(out, "    %s %s, %s\n",
                                  extend_bits == 32 ? "movsxd" : "movsx",
                                  left.text, narrow);
            } else if (extend_bits == 32) {
                /* Writing a 32-bit register clears the upper half. */
                ok = ae_emit_line(out, "    mov %s, %s\n", dword, dword);
            } else {
                ok = ae_emit_line(out, "    movzx %s, %s\n", dword, narrow);
            }
            goto done;
        }
        if (opcode == MACHINE_OP_DIVCHECK) {
            size_t label_id = context->next_label_id++;

            if (left.kind == ASM_OPERAND_REGISTER) {
                ok = ae_emit_line(out, "    test %s, %s\n", left.text, left.text);
            } else {
                ok = ae_emit_line(out, "    mov rcx, ") &&
                     ae_write_operand(out, &left) &&
                     ae_emit_line(out, "\n    test rcx, rcx\n");
            }
            /* The handler does not return, so the stack can simply be
             * realigned for the call. */
            ok = ok &&
                 ae_emit_line(out, "    jne .Lcalynda_divok_%zu\n", label_id) &&
                 ae_emit_line(out, "    and rsp, -16\n") &&
                 ae_emit_line(out, "    call __calynda_rt_division_by_zero\n") &&
                 ae_emit_line(out, ".Lcalynda_divok_%zu:\n", label_id);
            goto done;
        }
        if (ae_starts_with(mnemonic, "set")) {
            ok = ae_emit_setcc(out, mnemonic, &left);
            goto done;
        }
        if (opcode == MACHINE_OP_PUSH || opcode == MACHINE_OP_POP ||
            opcode == MACHINE_OP_NEG || opcode == MACHINE_OP_NOT) {
            ok = ae_emit_line(out, "    %s %s\n", mnemonic, left.text);
            goto done;
        }
        if (opcode == MACHINE_OP_DIV || opcode == MACHINE_OP_IDIV) {
            ok = ae_emit_div(out, mnemonic, &left, context->next_label_id++);
            goto done;
        }
        ae_set_error("the x86_64 backend has no encoding for instruction '%s'", instruction_text);
        goto done;
    }

    if (!ae_translate_machine_operand(context, unit, layout, &instruction->operands[0],
                                      true, &left) ||
        !ae_translate_machine_operand(context, unit, layout, &instruction->operands[1],
                                      false, &right)) {
        goto done;
    }

    if (opcode == MACHINE_OP_LEA) {
        lea_source = ae_starts_with(right.text, "QWORD PTR ") ? right.text + strlen("QWORD PTR ") : right.text;
        ok = ae_emit_line(out, "    lea %s, %s\n", left.text, lea_source);
    } else if (opcode == MACHINE_OP_SHL || opcode == MACHINE_OP_SHR || opcode == MACHINE_OP_SAR) {
        ok = ae_emit_shift(out, mnemonic, &left, &right);
    } else {
        ok = ae_emit_two_operand(out, mnemonic, &left, &right);
    }

done:
    ae_free_operand(&left);
    ae_free_operand(&right);
    return ok;
}
