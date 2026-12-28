#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/*  ARM64 frame access                                                 */
/* ------------------------------------------------------------------ */

/*
 * x18 is the emitter's address scratch. It is never allocated to a value and
 * is only live between two adjacent emitted instructions.
 *
 * `ldr`/`str` with a negative offset only reach 256 bytes below the frame
 * pointer and `add`/`sub` immediates stop at 4095, so larger frames compute
 * the address first.
 */
bool ae_arm64_emit_frame_address(FILE *out, const char *reg, size_t offset_below_fp) {
    if (offset_below_fp <= 4095) {
        return ae_emit_line(out, "    sub %s, x29, #%zu\n", reg, offset_below_fp);
    }
    return ae_emit_line(out, "    ldr %s, =%zu\n", reg, offset_below_fp) &&
           ae_emit_line(out, "    sub %s, x29, %s\n", reg, reg);
}

bool ae_arm64_emit_frame_mem(FILE *out, const char *op, const char *reg, size_t offset_below_fp) {
    if (offset_below_fp <= 256) {
        return ae_emit_line(out, "    %s %s, [x29, #-%zu]\n", op, reg, offset_below_fp);
    }
    return ae_arm64_emit_frame_address(out, "x18", offset_below_fp) &&
           ae_emit_line(out, "    %s %s, [x18]\n", op, reg);
}

/* Emits `ldr`/`str` for a translated memory operand. */
bool ae_arm64_emit_mem(FILE *out, const char *op, const char *reg, const char *memory_text) {
    static const char frame_prefix[] = "[x29, #-";

    if (strncmp(memory_text, frame_prefix, sizeof(frame_prefix) - 1) == 0) {
        char *end = NULL;
        unsigned long offset = strtoul(memory_text + sizeof(frame_prefix) - 1, &end, 10);

        if (end && strcmp(end, "]") == 0) {
            return ae_arm64_emit_frame_mem(out, op, reg, (size_t)offset);
        }
    }
    return ae_emit_line(out, "    %s %s, %s\n", op, reg, memory_text);
}

/* add/sub on sp by any amount. */
bool ae_arm64_emit_adjust_sp(FILE *out, const char *op, size_t bytes) {
    if (bytes == 0) {
        return true;
    }
    if (bytes <= 4095) {
        return ae_emit_line(out, "    %s sp, sp, #%zu\n", op, bytes);
    }
    return ae_emit_line(out, "    ldr x18, =%zu\n", bytes) &&
           ae_emit_line(out, "    %s sp, sp, x18\n", op);
}

/* ------------------------------------------------------------------ */
/*  ARM64 operand materialisation                                      */
/* ------------------------------------------------------------------ */

/* Loads an immediate ("#N") of any size into a register. `mov` only encodes
 * a limited set of constants; anything else comes from the literal pool. */
static bool ae_arm64_load_immediate(FILE *out, const char *reg, const char *immediate_text) {
    const char *digits = immediate_text[0] == '#' ? immediate_text + 1 : immediate_text;
    char *end = NULL;
    long long value = strtoll(digits, &end, 10);

    if (end && *end == '\0' && end != digits && value >= -65536 && value <= 65535) {
        return ae_emit_line(out, "    mov %s, #%lld\n", reg, value);
    }
    return ae_emit_line(out, "    ldr %s, =%s\n", reg, digits);
}

/* True if `operand` is an immediate in [0, max]; stores it in *value. */
static bool ae_arm64_small_immediate(const AsmOperand *operand, long long max, long long *value) {
    const char *digits;
    char *end = NULL;

    if (operand->kind != ASM_OPERAND_IMMEDIATE || !operand->text) {
        return false;
    }
    digits = operand->text[0] == '#' ? operand->text + 1 : operand->text;
    *value = strtoll(digits, &end, 10);
    return end && *end == '\0' && end != digits && *value >= 0 && *value <= max;
}

/* Puts the address of a thread_local variable in `reg`: the thread pointer
 * plus the variable's fixed offset (the local-exec TLS model). */
static bool ae_arm64_thread_local_address(FILE *out, const char *reg, const char *symbol) {
    return ae_emit_line(out, "    mrs %s, tpidr_el0\n", reg) &&
           ae_emit_line(out, "    add %s, %s, #:tprel_hi12:%s, lsl #12\n", reg, reg, symbol) &&
           ae_emit_line(out, "    add %s, %s, #:tprel_lo12_nc:%s\n", reg, reg, symbol);
}

/* Returns the register that holds `operand`'s value, loading it into
 * `scratch` first when it is not already in a register. NULL on failure. */
static const char *ae_arm64_value_register(FILE *out, const AsmOperand *operand, const char *scratch) {
    switch (operand->kind) {
    case ASM_OPERAND_REGISTER:
        return operand->text;
    case ASM_OPERAND_MEMORY:
        return ae_arm64_emit_mem(out, "ldr", scratch, operand->text) ? scratch : NULL;
    case ASM_OPERAND_IMMEDIATE:
        return ae_arm64_load_immediate(out, scratch, operand->text) ? scratch : NULL;
    case ASM_OPERAND_ADDRESS:
        return ae_emit_line(out, "    adrp %s, %s\n", scratch, operand->text) &&
               ae_emit_line(out, "    add %s, %s, :lo12:%s\n", scratch, scratch, operand->text)
            ? scratch : NULL;
    case ASM_OPERAND_GLOBAL:
        return ae_emit_line(out, "    adrp %s, %s\n", scratch, operand->text) &&
               ae_emit_line(out, "    ldr %s, [%s, :lo12:%s]\n", scratch, scratch, operand->text)
            ? scratch : NULL;
    case ASM_OPERAND_THREAD_LOCAL:
        return ae_arm64_thread_local_address(out, scratch, operand->text) &&
               ae_emit_line(out, "    ldr %s, [%s]\n", scratch, scratch)
            ? scratch : NULL;
    default:
        ae_set_error("the aarch64 backend cannot use '%s' as a value operand",
                     operand->text ? operand->text : "?");
        return NULL;
    }
}

/* msub Rd, Rm, Rn, Ra: Rd = Ra - Rm * Rn (the remainder after a division). */
bool ae_arm64_emit_msub(FILE *out,
                        const AsmOperand *dest,
                        const AsmOperand *rm,
                        const AsmOperand *rn,
                        const AsmOperand *ra) {
    const char *d = dest->kind == ASM_OPERAND_REGISTER ? dest->text : "x16";
    const char *m = ae_arm64_value_register(out, rm, "x16");
    const char *n = m ? ae_arm64_value_register(out, rn, "x17") : NULL;
    /* x18 may serve as the address scratch while loading the others, so it
     * is filled last. */
    const char *a = n ? ae_arm64_value_register(out, ra, "x18") : NULL;

    if (!a || !ae_emit_line(out, "    msub %s, %s, %s, %s\n", d, m, n, a)) {
        return false;
    }
    if (dest->kind == ASM_OPERAND_REGISTER) {
        return true;
    }
    if (dest->kind == ASM_OPERAND_MEMORY) {
        return ae_arm64_emit_mem(out, "str", "x16", dest->text);
    }
    ae_set_error("the aarch64 backend cannot store a remainder into '%s'",
                 dest->text ? dest->text : "?");
    return false;
}

/* Branches to the runtime's division-by-zero handler when `divisor` is 0. */
bool ae_arm64_emit_divcheck(FILE *out, const AsmOperand *divisor, size_t label_id) {
    const char *reg = ae_arm64_value_register(out, divisor, "x17");

    return reg &&
           ae_emit_line(out, "    cbnz %s, .Lcalynda_divok_%zu\n", reg, label_id) &&
           ae_emit_line(out, "    bl __calynda_rt_division_by_zero\n") &&
           ae_emit_line(out, ".Lcalynda_divok_%zu:\n", label_id);
}

/* ------------------------------------------------------------------ */
/*  ARM64 mov helper: handles reg/imm/mem combinations                 */
/* ------------------------------------------------------------------ */

bool ae_arm64_emit_mov(FILE *out, AsmOperand *dest, AsmOperand *src) {
    const char *value;

    /* reg ← anything: load straight into the destination. */
    if (dest->kind == ASM_OPERAND_REGISTER) {
        if (src->kind == ASM_OPERAND_REGISTER) {
            return ae_emit_line(out, "    mov %s, %s\n", dest->text, src->text);
        }
        return ae_arm64_value_register(out, src, dest->text) != NULL;
    }

    /* memory or global ← anything: the value goes through x17 unless it is
     * already in a register. */
    value = ae_arm64_value_register(out, src, "x17");
    if (!value) {
        return false;
    }
    if (dest->kind == ASM_OPERAND_MEMORY) {
        return ae_arm64_emit_mem(out, "str", value, dest->text);
    }
    if (dest->kind == ASM_OPERAND_GLOBAL) {
        return ae_emit_line(out, "    adrp x16, %s\n", dest->text) &&
               ae_emit_line(out, "    str %s, [x16, :lo12:%s]\n", value, dest->text);
    }
    if (dest->kind == ASM_OPERAND_THREAD_LOCAL) {
        return ae_arm64_thread_local_address(out, "x16", dest->text) &&
               ae_emit_line(out, "    str %s, [x16]\n", value);
    }
    ae_set_error("the aarch64 backend cannot store into '%s'", dest->text ? dest->text : "?");
    return false;
}

/* ------------------------------------------------------------------ */
/*  ARM64 3-operand ALU helper                                         */
/* ------------------------------------------------------------------ */

bool ae_arm64_emit_alu3(FILE *out,
                        const char *mnemonic,
                        AsmOperand *dest,
                        AsmOperand *src1,
                        AsmOperand *src2) {
    const char *d = dest->kind == ASM_OPERAND_REGISTER ? dest->text : "x16";
    const char *s1;
    char s2_text[32];
    const char *s2;
    long long small;
    bool is_add_sub = strcmp(mnemonic, "add") == 0 || strcmp(mnemonic, "sub") == 0;
    bool is_shift = strcmp(mnemonic, "lsl") == 0 || strcmp(mnemonic, "lsr") == 0 ||
                    strcmp(mnemonic, "asr") == 0;

    /* The first source is always a register; the second may stay an
     * immediate only where the instruction can encode it. */
    s1 = ae_arm64_value_register(out, src1, "x16");
    if (!s1) {
        return false;
    }
    if ((is_add_sub && ae_arm64_small_immediate(src2, 4095, &small)) ||
        (is_shift && ae_arm64_small_immediate(src2, 63, &small))) {
        snprintf(s2_text, sizeof(s2_text), "#%lld", small);
        s2 = s2_text;
    } else {
        s2 = ae_arm64_value_register(out, src2, "x17");
        if (!s2) {
            return false;
        }
    }

    if (!ae_emit_line(out, "    %s %s, %s, %s\n", mnemonic, d, s1, s2)) {
        return false;
    }
    if (dest->kind == ASM_OPERAND_REGISTER) {
        return true;
    }
    if (dest->kind == ASM_OPERAND_MEMORY) {
        return ae_arm64_emit_mem(out, "str", "x16", dest->text);
    }
    if (dest->kind == ASM_OPERAND_GLOBAL) {
        return ae_emit_line(out, "    adrp x17, %s\n", dest->text) &&
               ae_emit_line(out, "    str x16, [x17, :lo12:%s]\n", dest->text);
    }
    if (dest->kind == ASM_OPERAND_THREAD_LOCAL) {
        return ae_arm64_thread_local_address(out, "x17", dest->text) &&
               ae_emit_line(out, "    str x16, [x17]\n");
    }
    ae_set_error("the aarch64 backend cannot store a '%s' result into '%s'",
                 mnemonic, dest->text ? dest->text : "?");
    return false;
}

/* ------------------------------------------------------------------ */
/*  ARM64 two-operand instruction helper                               */
/* ------------------------------------------------------------------ */

bool ae_arm64_emit_two_op(FILE *out,
                          const char *mnemonic,
                          AsmOperand *left,
                          AsmOperand *right,
                          AsmEmitContext *context,
                          const MachineUnit *unit,
                          const AsmUnitLayout *layout) {
    (void)context;
    (void)unit;
    (void)layout;

    if (strcmp(mnemonic, "mov") == 0) {
        return ae_arm64_emit_mov(out, left, right);
    }
    if (strcmp(mnemonic, "cmp") == 0) {
        const char *l = ae_arm64_value_register(out, left, "x16");
        const char *r;
        long long small;

        if (!l) {
            return false;
        }
        if (ae_arm64_small_immediate(right, 4095, &small)) {
            return ae_emit_line(out, "    cmp %s, #%lld\n", l, small);
        }
        r = ae_arm64_value_register(out, right, "x17");
        return r && ae_emit_line(out, "    cmp %s, %s\n", l, r);
    }
    if (strcmp(mnemonic, "neg") == 0 || strcmp(mnemonic, "mvn") == 0) {
        /* neg Xd, Xn / mvn Xd, Xn */
        const char *src = ae_arm64_value_register(out, right, "x17");

        if (!src) {
            return false;
        }
        if (left->kind == ASM_OPERAND_MEMORY) {
            return ae_emit_line(out, "    %s x16, %s\n", mnemonic, src) &&
                   ae_arm64_emit_mem(out, "str", "x16", left->text);
        }
        return ae_emit_line(out, "    %s %s, %s\n", mnemonic, left->text, src);
    }
    if (strcmp(mnemonic, "lea") == 0) {
        /* lea Xd, frame/spill/helper → compute address using sub from FP */
        if (right->kind == ASM_OPERAND_MEMORY) {
            /* Parse [x29, #-N] to extract offset */
            const char *hash = strchr(right->text, '#');

            if (hash && hash[1] == '-') {
                size_t offset = (size_t)strtoul(hash + 2, NULL, 10);

                if (left->kind == ASM_OPERAND_MEMORY) {
                    return ae_arm64_emit_frame_address(out, "x16", offset) &&
                           ae_arm64_emit_mem(out, "str", "x16", left->text);
                }
                return ae_arm64_emit_frame_address(out, left->text, offset);
            }
        }
        /* Fallback: mov */
        return ae_arm64_emit_mov(out, left, right);
    }
    /* Generic two-operand fallback */
    return ae_emit_line(out, "    %s %s, %s\n", mnemonic, left->text, right->text);
}

/* ------------------------------------------------------------------ */
/*  AArch64 floating point. F0/F1 are d0/d1; x17 is scratch.            */
/*  See AeFloatOp in asm_emit_internal.h.                               */
/* ------------------------------------------------------------------ */

bool ae_emit_float_instruction_aarch64(FILE *out, AeFloatOp op,
                                       int register_index, const AsmOperand *operand) {
    const char *fp = register_index == 0 ? "d0" : "d1";
    const char *reg = NULL;
    const char *condition = NULL;

    if (op == AE_FP_LOAD || op == AE_FP_CONV_S || op == AE_FP_CONV_U) {
        reg = ae_arm64_value_register(out, operand, "x17");
        if (!reg) {
            return false;
        }
    } else if (operand) {
        if (operand->kind != ASM_OPERAND_REGISTER) {
            ae_set_error("the aarch64 backend needs a register for the result of a floating-point operation, not '%s'",
                         operand->text ? operand->text : "?");
            return false;
        }
        reg = operand->text;
    }

    switch (op) {
    case AE_FP_LOAD:    return ae_emit_line(out, "    fmov %s, %s\n", fp, reg);
    case AE_FP_CONV_S:  return ae_emit_line(out, "    scvtf %s, %s\n", fp, reg);
    case AE_FP_CONV_U:  return ae_emit_line(out, "    ucvtf %s, %s\n", fp, reg);
    case AE_FP_ADD:     return ae_emit_line(out, "    fadd d0, d0, d1\n");
    case AE_FP_SUB:     return ae_emit_line(out, "    fsub d0, d0, d1\n");
    case AE_FP_MUL:     return ae_emit_line(out, "    fmul d0, d0, d1\n");
    case AE_FP_DIV:     return ae_emit_line(out, "    fdiv d0, d0, d1\n");
    case AE_FP_NEG:     return ae_emit_line(out, "    fneg d0, d0\n");
    case AE_FP_ROUND32: return ae_emit_line(out, "    fcvt s0, d0\n    fcvt d0, s0\n");
    case AE_FP_STORE:   return ae_emit_line(out, "    fmov %s, d0\n", reg);
    /* These conditions are all false when either side is NaN, except ne. */
    case AE_FP_EQ:      condition = "eq"; break;
    case AE_FP_NE:      condition = "ne"; break;
    case AE_FP_LT:      condition = "mi"; break;
    case AE_FP_LE:      condition = "ls"; break;
    case AE_FP_GT:      condition = "gt"; break;
    case AE_FP_GE:      condition = "ge"; break;
    case AE_FP_TOINT_S: return ae_emit_line(out, "    fcvtzs %s, d0\n", reg);
    case AE_FP_TOINT_U: return ae_emit_line(out, "    fcvtzu %s, d0\n", reg);
    }
    return ae_emit_line(out, "    fcmp d0, d1\n    cset %s, %s\n", reg, condition);
}
