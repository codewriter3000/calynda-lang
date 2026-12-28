#include "asm_emit_internal.h"

/*
 * What each back end does with each machine opcode.
 *
 * These switches have no default, and a missing case is a compile error
 * here: an opcode added to machine_opcodes.def does not build until every
 * back end has said whether it encodes it, expands it, or must never see it.
 * A back end handed a foreign instruction reports a compiler bug by name
 * instead of writing text the assembler rejects.
 */
#pragma GCC diagnostic error "-Wswitch-enum"

AeOpcodeRole ae_x86_64_opcode_role(MachineOpcode opcode) {
    switch (opcode) {
    /* x86-64 instructions, two-operand form. */
    case MACHINE_OP_ADD: case MACHINE_OP_AND: case MACHINE_OP_LEA: case MACHINE_OP_MOV:
    case MACHINE_OP_NEG: case MACHINE_OP_POP: case MACHINE_OP_PUSH: case MACHINE_OP_RET:
    case MACHINE_OP_SUB: case MACHINE_OP_CMP: case MACHINE_OP_CALL: case MACHINE_OP_DIV:
    case MACHINE_OP_NOT: case MACHINE_OP_CQO: case MACHINE_OP_DEC: case MACHINE_OP_IDIV:
    case MACHINE_OP_IMUL: case MACHINE_OP_INC: case MACHINE_OP_JMP: case MACHINE_OP_JNE:
    case MACHINE_OP_OR: case MACHINE_OP_SAR: case MACHINE_OP_SHL: case MACHINE_OP_SHR:
    case MACHINE_OP_SETA: case MACHINE_OP_SETAE: case MACHINE_OP_SETB: case MACHINE_OP_SETBE:
    case MACHINE_OP_SETE: case MACHINE_OP_SETG: case MACHINE_OP_SETGE: case MACHINE_OP_SETL:
    case MACHINE_OP_SETLE: case MACHINE_OP_SETNE: case MACHINE_OP_XOR:
        return AE_OPCODE_NATIVE;

    case MACHINE_OP_DIVCHECK: case MACHINE_OP_EXTEND_S8: case MACHINE_OP_EXTEND_S16:
    case MACHINE_OP_EXTEND_S32: case MACHINE_OP_EXTEND_U8: case MACHINE_OP_EXTEND_U16:
    case MACHINE_OP_EXTEND_U32: case MACHINE_OP_FP_LOAD0: case MACHINE_OP_FP_LOAD1:
    case MACHINE_OP_FP_CONV0_S: case MACHINE_OP_FP_CONV0_U: case MACHINE_OP_FP_CONV1_S:
    case MACHINE_OP_FP_CONV1_U: case MACHINE_OP_FP_STORE: case MACHINE_OP_FP_TOINT_S:
    case MACHINE_OP_FP_TOINT_U: case MACHINE_OP_FP_ROUND32: case MACHINE_OP_FP_NEG:
    case MACHINE_OP_FP_ADD: case MACHINE_OP_FP_SUB: case MACHINE_OP_FP_MUL:
    case MACHINE_OP_FP_DIV: case MACHINE_OP_FP_EQ: case MACHINE_OP_FP_NE: case MACHINE_OP_FP_LT:
    case MACHINE_OP_FP_LE: case MACHINE_OP_FP_GT: case MACHINE_OP_FP_GE:
        return AE_OPCODE_PSEUDO;

    /* Written only for the other targets. */
    case MACHINE_OP_ASR: case MACHINE_OP_EOR: case MACHINE_OP_LSL: case MACHINE_OP_LSR:
    case MACHINE_OP_MUL: case MACHINE_OP_MVN: case MACHINE_OP_ORR: case MACHINE_OP_B:
    case MACHINE_OP_B_NE: case MACHINE_OP_BL: case MACHINE_OP_CSET: case MACHINE_OP_MSUB:
    case MACHINE_OP_SDIV: case MACHINE_OP_UDIV: case MACHINE_OP_ADDI: case MACHINE_OP_BNE:
    case MACHINE_OP_DIVU: case MACHINE_OP_J: case MACHINE_OP_REM: case MACHINE_OP_REMU:
    case MACHINE_OP_SEQZ: case MACHINE_OP_SLT: case MACHINE_OP_SLTU: case MACHINE_OP_SNEZ:
    case MACHINE_OP_XORI:
        return AE_OPCODE_FOREIGN;

    case MACHINE_OPCODE_COUNT:
        break;
    }
    return AE_OPCODE_FOREIGN;
}

AeOpcodeRole ae_aarch64_opcode_role(MachineOpcode opcode) {
    switch (opcode) {
    /* AArch64 instructions. */
    case MACHINE_OP_ADD: case MACHINE_OP_AND: case MACHINE_OP_LEA: case MACHINE_OP_MOV:
    case MACHINE_OP_NEG: case MACHINE_OP_POP: case MACHINE_OP_PUSH: case MACHINE_OP_RET:
    case MACHINE_OP_SUB: case MACHINE_OP_CMP: case MACHINE_OP_ASR: case MACHINE_OP_EOR:
    case MACHINE_OP_LSL: case MACHINE_OP_LSR: case MACHINE_OP_MUL: case MACHINE_OP_MVN:
    case MACHINE_OP_ORR: case MACHINE_OP_B: case MACHINE_OP_B_NE: case MACHINE_OP_BL:
    case MACHINE_OP_CSET: case MACHINE_OP_MSUB: case MACHINE_OP_SDIV: case MACHINE_OP_UDIV:
        return AE_OPCODE_NATIVE;

    case MACHINE_OP_DIVCHECK: case MACHINE_OP_EXTEND_S8: case MACHINE_OP_EXTEND_S16:
    case MACHINE_OP_EXTEND_S32: case MACHINE_OP_EXTEND_U8: case MACHINE_OP_EXTEND_U16:
    case MACHINE_OP_EXTEND_U32: case MACHINE_OP_FP_LOAD0: case MACHINE_OP_FP_LOAD1:
    case MACHINE_OP_FP_CONV0_S: case MACHINE_OP_FP_CONV0_U: case MACHINE_OP_FP_CONV1_S:
    case MACHINE_OP_FP_CONV1_U: case MACHINE_OP_FP_STORE: case MACHINE_OP_FP_TOINT_S:
    case MACHINE_OP_FP_TOINT_U: case MACHINE_OP_FP_ROUND32: case MACHINE_OP_FP_NEG:
    case MACHINE_OP_FP_ADD: case MACHINE_OP_FP_SUB: case MACHINE_OP_FP_MUL:
    case MACHINE_OP_FP_DIV: case MACHINE_OP_FP_EQ: case MACHINE_OP_FP_NE: case MACHINE_OP_FP_LT:
    case MACHINE_OP_FP_LE: case MACHINE_OP_FP_GT: case MACHINE_OP_FP_GE:
        return AE_OPCODE_PSEUDO;

    /* Written only for the other targets. */
    case MACHINE_OP_CALL: case MACHINE_OP_DIV: case MACHINE_OP_NOT: case MACHINE_OP_CQO:
    case MACHINE_OP_DEC: case MACHINE_OP_IDIV: case MACHINE_OP_IMUL: case MACHINE_OP_INC:
    case MACHINE_OP_JMP: case MACHINE_OP_JNE: case MACHINE_OP_OR: case MACHINE_OP_SAR:
    case MACHINE_OP_SHL: case MACHINE_OP_SHR: case MACHINE_OP_SETA: case MACHINE_OP_SETAE:
    case MACHINE_OP_SETB: case MACHINE_OP_SETBE: case MACHINE_OP_SETE: case MACHINE_OP_SETG:
    case MACHINE_OP_SETGE: case MACHINE_OP_SETL: case MACHINE_OP_SETLE: case MACHINE_OP_SETNE:
    case MACHINE_OP_XOR: case MACHINE_OP_ADDI: case MACHINE_OP_BNE: case MACHINE_OP_DIVU:
    case MACHINE_OP_J: case MACHINE_OP_REM: case MACHINE_OP_REMU: case MACHINE_OP_SEQZ:
    case MACHINE_OP_SLT: case MACHINE_OP_SLTU: case MACHINE_OP_SNEZ: case MACHINE_OP_XORI:
        return AE_OPCODE_FOREIGN;

    case MACHINE_OPCODE_COUNT:
        break;
    }
    return AE_OPCODE_FOREIGN;
}

AeOpcodeRole ae_riscv64_opcode_role(MachineOpcode opcode) {
    switch (opcode) {
    /* RISC-V instructions, and the AArch64 spellings this back end re-spells. */
    case MACHINE_OP_ADD: case MACHINE_OP_AND: case MACHINE_OP_LEA: case MACHINE_OP_MOV:
    case MACHINE_OP_NEG: case MACHINE_OP_POP: case MACHINE_OP_PUSH: case MACHINE_OP_RET:
    case MACHINE_OP_SUB: case MACHINE_OP_CALL: case MACHINE_OP_DIV: case MACHINE_OP_NOT:
    case MACHINE_OP_ASR: case MACHINE_OP_EOR: case MACHINE_OP_LSL: case MACHINE_OP_LSR:
    case MACHINE_OP_MUL: case MACHINE_OP_MVN: case MACHINE_OP_ORR: case MACHINE_OP_ADDI:
    case MACHINE_OP_BNE: case MACHINE_OP_DIVU: case MACHINE_OP_J: case MACHINE_OP_REM:
    case MACHINE_OP_REMU: case MACHINE_OP_SEQZ: case MACHINE_OP_SLT: case MACHINE_OP_SLTU:
    case MACHINE_OP_SNEZ: case MACHINE_OP_XORI:
        return AE_OPCODE_NATIVE;

    case MACHINE_OP_DIVCHECK: case MACHINE_OP_EXTEND_S8: case MACHINE_OP_EXTEND_S16:
    case MACHINE_OP_EXTEND_S32: case MACHINE_OP_EXTEND_U8: case MACHINE_OP_EXTEND_U16:
    case MACHINE_OP_EXTEND_U32: case MACHINE_OP_FP_LOAD0: case MACHINE_OP_FP_LOAD1:
    case MACHINE_OP_FP_CONV0_S: case MACHINE_OP_FP_CONV0_U: case MACHINE_OP_FP_CONV1_S:
    case MACHINE_OP_FP_CONV1_U: case MACHINE_OP_FP_STORE: case MACHINE_OP_FP_TOINT_S:
    case MACHINE_OP_FP_TOINT_U: case MACHINE_OP_FP_ROUND32: case MACHINE_OP_FP_NEG:
    case MACHINE_OP_FP_ADD: case MACHINE_OP_FP_SUB: case MACHINE_OP_FP_MUL:
    case MACHINE_OP_FP_DIV: case MACHINE_OP_FP_EQ: case MACHINE_OP_FP_NE: case MACHINE_OP_FP_LT:
    case MACHINE_OP_FP_LE: case MACHINE_OP_FP_GT: case MACHINE_OP_FP_GE:
        return AE_OPCODE_PSEUDO;

    /* Written only for the other targets. */
    case MACHINE_OP_CMP: case MACHINE_OP_CQO: case MACHINE_OP_DEC: case MACHINE_OP_IDIV:
    case MACHINE_OP_IMUL: case MACHINE_OP_INC: case MACHINE_OP_JMP: case MACHINE_OP_JNE:
    case MACHINE_OP_OR: case MACHINE_OP_SAR: case MACHINE_OP_SHL: case MACHINE_OP_SHR:
    case MACHINE_OP_SETA: case MACHINE_OP_SETAE: case MACHINE_OP_SETB: case MACHINE_OP_SETBE:
    case MACHINE_OP_SETE: case MACHINE_OP_SETG: case MACHINE_OP_SETGE: case MACHINE_OP_SETL:
    case MACHINE_OP_SETLE: case MACHINE_OP_SETNE: case MACHINE_OP_XOR: case MACHINE_OP_B:
    case MACHINE_OP_B_NE: case MACHINE_OP_BL: case MACHINE_OP_CSET: case MACHINE_OP_MSUB:
    case MACHINE_OP_SDIV: case MACHINE_OP_UDIV:
        return AE_OPCODE_FOREIGN;

    case MACHINE_OPCODE_COUNT:
        break;
    }
    return AE_OPCODE_FOREIGN;
}

bool ae_check_opcode_role(const char *target_name, AeOpcodeRole role,
                          const MachineInstruction *instruction) {
    if (role != AE_OPCODE_FOREIGN) {
        return true;
    }
    ae_set_error("the %s backend was given '%s', which is not an instruction for that target",
                 target_name, instruction->text);
    return false;
}
