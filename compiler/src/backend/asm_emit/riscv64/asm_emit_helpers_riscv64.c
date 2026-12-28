#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

static bool ae_rv64_immediate_fits_i12(long long value) {
    return value >= -2048 && value <= 2047;
}

static const char *ae_rv64_pick_scratch(const char *avoid1,
                                        const char *avoid2,
                                        const char *avoid3) {
    static const char *candidates[] = {"t6", "t0", "s1"};
    size_t index;

    for (index = 0; index < sizeof(candidates) / sizeof(candidates[0]); index++) {
        const char *candidate = candidates[index];

        if ((avoid1 && strcmp(candidate, avoid1) == 0) ||
            (avoid2 && strcmp(candidate, avoid2) == 0) ||
            (avoid3 && strcmp(candidate, avoid3) == 0)) {
            continue;
        }
        return candidate;
    }

    return NULL;
}

static bool ae_rv64_parse_memory_operand(const char *memory_text,
                                         long long *offset_out,
                                         char **base_reg_out) {
    const char *paren;
    const char *close_paren;
    char *offset_text;
    char *end_ptr;
    long long offset;

    if (!memory_text || !offset_out || !base_reg_out) {
        return false;
    }

    paren = strchr(memory_text, '(');
    close_paren = paren ? strchr(paren + 1, ')') : NULL;
    if (!paren || !close_paren || close_paren[1] != '\0') {
        return false;
    }

    offset_text = ae_copy_text_n(memory_text, (size_t)(paren - memory_text));
    if (!offset_text) {
        return false;
    }

    end_ptr = NULL;
    offset = strtoll(offset_text, &end_ptr, 10);
    if (!end_ptr || *end_ptr != '\0') {
        free(offset_text);
        return false;
    }

    *base_reg_out = ae_copy_text_n(paren + 1, (size_t)(close_paren - paren - 1));
    free(offset_text);
    if (!*base_reg_out) {
        return false;
    }

    *offset_out = offset;
    return true;
}

static bool ae_rv64_emit_immediate_op(FILE *out,
                                      const char *mnemonic,
                                      const char *dest_reg,
                                      const char *src_reg,
                                      const char *immediate_text) {
    char *end_ptr = NULL;
    long long immediate = 0;
    const char *scratch_reg;
    const char *register_mnemonic;

    if (!out || !mnemonic || !dest_reg || !src_reg || !immediate_text) {
        return false;
    }

    immediate = strtoll(immediate_text, &end_ptr, 10);
    if (end_ptr && *end_ptr == '\0' && ae_rv64_immediate_fits_i12(immediate)) {
        return ae_emit_line(out,
                            "    %s %s, %s, %s\n",
                            mnemonic,
                            dest_reg,
                            src_reg,
                            immediate_text);
    }

    if (strcmp(mnemonic, "addi") == 0) {
        register_mnemonic = "add";
    } else if (strcmp(mnemonic, "xori") == 0) {
        register_mnemonic = "xor";
    } else {
        return false;
    }

    scratch_reg = ae_rv64_pick_scratch(dest_reg, src_reg, NULL);
    if (!scratch_reg) {
        return false;
    }

    return ae_emit_line(out, "    li %s, %s\n", scratch_reg, immediate_text) &&
           ae_emit_line(out,
                        "    %s %s, %s, %s\n",
                        register_mnemonic,
                        dest_reg,
                        src_reg,
                        scratch_reg);
}

bool ae_rv64_emit_address(FILE *out, const char *dest_reg, const char *memory_text) {
    long long offset;
    char *base_reg = NULL;
    const char *scratch_reg;
    bool ok;

    if (!out || !dest_reg || !memory_text) {
        return false;
    }

    if (!ae_rv64_parse_memory_operand(memory_text, &offset, &base_reg)) {
        return false;
    }

    if (ae_rv64_immediate_fits_i12(offset)) {
        ok = ae_emit_line(out, "    addi %s, %s, %lld\n", dest_reg, base_reg, offset);
        free(base_reg);
        return ok;
    }

    scratch_reg = ae_rv64_pick_scratch(dest_reg, base_reg, NULL);
    if (!scratch_reg) {
        free(base_reg);
        return false;
    }

    ok = ae_emit_line(out, "    li %s, %lld\n", scratch_reg, offset) &&
         ae_emit_line(out, "    add %s, %s, %s\n", dest_reg, base_reg, scratch_reg);
    free(base_reg);
    return ok;
}

bool ae_rv64_emit_load(FILE *out, const char *dest_reg, const char *memory_text) {
    long long offset;
    char *base_reg = NULL;
    const char *scratch_reg;
    bool ok;

    if (!out || !dest_reg || !memory_text) {
        return false;
    }

    if (!ae_rv64_parse_memory_operand(memory_text, &offset, &base_reg) ||
        ae_rv64_immediate_fits_i12(offset)) {
        free(base_reg);
        return ae_emit_line(out, "    ld %s, %s\n", dest_reg, memory_text);
    }

    scratch_reg = ae_rv64_pick_scratch(dest_reg, base_reg, NULL);
    if (!scratch_reg) {
        free(base_reg);
        return false;
    }

    ok = ae_emit_line(out, "    li %s, %lld\n", scratch_reg, offset) &&
         ae_emit_line(out, "    add %s, %s, %s\n", scratch_reg, base_reg, scratch_reg) &&
         ae_emit_line(out, "    ld %s, 0(%s)\n", dest_reg, scratch_reg);
    free(base_reg);
    return ok;
}

bool ae_rv64_emit_store(FILE *out, const char *src_reg, const char *memory_text) {
    long long offset;
    char *base_reg = NULL;
    const char *scratch_reg;
    bool ok;

    if (!out || !src_reg || !memory_text) {
        return false;
    }

    if (!ae_rv64_parse_memory_operand(memory_text, &offset, &base_reg) ||
        ae_rv64_immediate_fits_i12(offset)) {
        free(base_reg);
        return ae_emit_line(out, "    sd %s, %s\n", src_reg, memory_text);
    }

    scratch_reg = ae_rv64_pick_scratch(src_reg, base_reg, NULL);
    if (!scratch_reg) {
        free(base_reg);
        return false;
    }

    ok = ae_emit_line(out, "    li %s, %lld\n", scratch_reg, offset) &&
         ae_emit_line(out, "    add %s, %s, %s\n", scratch_reg, base_reg, scratch_reg) &&
         ae_emit_line(out, "    sd %s, 0(%s)\n", src_reg, scratch_reg);
    free(base_reg);
    return ok;
}

bool ae_rv64_emit_stack_adjust(FILE *out, long long delta) {
    if (!out) {
        return false;
    }

    if (delta == 0) {
        return true;
    }

    if (ae_rv64_immediate_fits_i12(delta)) {
        return ae_emit_line(out, "    addi sp, sp, %lld\n", delta);
    }

    return ae_emit_line(out, "    li t6, %lld\n", delta) &&
           ae_emit_line(out, "    add sp, sp, t6\n");
}

/* ------------------------------------------------------------------ */
/*  RV64 mov helper: handles reg/imm/mem/addr combinations             */
/* ------------------------------------------------------------------ */

/* Returns the register that holds `operand`'s value, loading it into
 * `scratch` first when it is not already in a register. NULL on failure. */
static const char *ae_rv64_value_register(FILE *out, const AsmOperand *operand, const char *scratch) {
    switch (operand->kind) {
    case ASM_OPERAND_REGISTER:
        return operand->text;
    case ASM_OPERAND_IMMEDIATE:
        return ae_emit_line(out, "    li %s, %s\n", scratch, operand->text) ? scratch : NULL;
    case ASM_OPERAND_MEMORY:
        return ae_rv64_emit_load(out, scratch, operand->text) ? scratch : NULL;
    case ASM_OPERAND_ADDRESS:
        return ae_emit_line(out, "    la %s, %s\n", scratch, operand->text) ? scratch : NULL;
    case ASM_OPERAND_GLOBAL:
        return ae_emit_line(out, "    la %s, %s\n", scratch, operand->text) &&
               ae_emit_line(out, "    ld %s, 0(%s)\n", scratch, scratch)
            ? scratch : NULL;
    case ASM_OPERAND_THREAD_LOCAL:
        /* The thread pointer (tp) plus the variable's fixed offset. */
        return ae_emit_line(out, "    lui %s, %%tprel_hi(%s)\n", scratch, operand->text) &&
               ae_emit_line(out, "    add %s, %s, tp, %%tprel_add(%s)\n", scratch, scratch, operand->text) &&
               ae_emit_line(out, "    ld %s, %%tprel_lo(%s)(%s)\n", scratch, operand->text, scratch)
            ? scratch : NULL;
    default:
        ae_set_error("the riscv64 backend cannot use '%s' as a value operand",
                     operand->text ? operand->text : "?");
        return NULL;
    }
}

bool ae_rv64_emit_mov(FILE *out, AsmOperand *dest, AsmOperand *src) {
    const char *value;

    /* reg ← anything: load straight into the destination. */
    if (dest->kind == ASM_OPERAND_REGISTER) {
        if (src->kind == ASM_OPERAND_REGISTER) {
            return ae_emit_line(out, "    mv %s, %s\n", dest->text, src->text);
        }
        return ae_rv64_value_register(out, src, dest->text) != NULL;
    }

    /* memory or global ← anything: the value goes through s1 unless it is
     * already in a register (t0 is used to form the address). */
    value = ae_rv64_value_register(out, src, "s1");
    if (!value) {
        return false;
    }
    if (dest->kind == ASM_OPERAND_MEMORY) {
        return ae_rv64_emit_store(out, value, dest->text);
    }
    if (dest->kind == ASM_OPERAND_GLOBAL) {
        return ae_emit_line(out, "    la t0, %s\n", dest->text) &&
               ae_emit_line(out, "    sd %s, 0(t0)\n", value);
    }
    if (dest->kind == ASM_OPERAND_THREAD_LOCAL) {
        return ae_emit_line(out, "    lui t0, %%tprel_hi(%s)\n", dest->text) &&
               ae_emit_line(out, "    add t0, t0, tp, %%tprel_add(%s)\n", dest->text) &&
               ae_emit_line(out, "    sd %s, %%tprel_lo(%s)(t0)\n", value, dest->text);
    }
    ae_set_error("the riscv64 backend cannot store into '%s'", dest->text ? dest->text : "?");
    return false;
}

/* ------------------------------------------------------------------ */
/*  RV64 3-operand ALU helper                                          */
/* ------------------------------------------------------------------ */

bool ae_rv64_emit_alu3(FILE *out, const char *mnemonic,
                       AsmOperand *dest, AsmOperand *src1, AsmOperand *src2) {
    const char *d = dest->text;
    const char *s1 = src1->text;
    const char *s2 = src2->text;
    bool ok;

    /* Both sources are registers: anything else is loaded into scratch. */
    s1 = ae_rv64_value_register(out, src1, "t0");
    s2 = s1 ? ae_rv64_value_register(out, src2, "s1") : NULL;
    if (!s1 || !s2) {
        return false;
    }

    if (dest->kind == ASM_OPERAND_GLOBAL) {
        return ae_emit_line(out, "    %s s1, %s, %s\n", mnemonic, s1, s2) &&
               ae_emit_line(out, "    la t0, %s\n", dest->text) &&
               ae_emit_line(out, "    sd s1, 0(t0)\n");
    }
    if (dest->kind == ASM_OPERAND_THREAD_LOCAL) {
        return ae_emit_line(out, "    %s s1, %s, %s\n", mnemonic, s1, s2) &&
               ae_emit_line(out, "    lui t0, %%tprel_hi(%s)\n", dest->text) &&
               ae_emit_line(out, "    add t0, t0, tp, %%tprel_add(%s)\n", dest->text) &&
               ae_emit_line(out, "    sd s1, %%tprel_lo(%s)(t0)\n", dest->text);
    }
    if (dest->kind == ASM_OPERAND_MEMORY) {
        ok = ae_emit_line(out, "    %s t0, %s, %s\n", mnemonic, s1, s2) &&
             ae_rv64_emit_store(out, "t0", dest->text);
    } else {
        ok = ae_emit_line(out, "    %s %s, %s, %s\n", mnemonic, d, s1, s2);
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/*  RV64 two-operand instruction helper                                */
/* ------------------------------------------------------------------ */

bool ae_rv64_emit_two_op(FILE *out, const char *mnemonic,
                         AsmOperand *left, AsmOperand *right,
                         AsmEmitContext *context, const MachineUnit *unit,
                         const AsmUnitLayout *layout) {
    (void)context;
    (void)unit;
    (void)layout;

    if (strcmp(mnemonic, "mov") == 0) {
        return ae_rv64_emit_mov(out, left, right);
    }
    /* neg Xd, Xn / not Xd, Xn — two-operand form */
    if (strcmp(mnemonic, "neg") == 0 || strcmp(mnemonic, "not") == 0 ||
        strcmp(mnemonic, "seqz") == 0 || strcmp(mnemonic, "snez") == 0) {
        const char *src = ae_rv64_value_register(out, right, "t0");

        if (!src) {
            return false;
        }
        if (left->kind == ASM_OPERAND_MEMORY) {
            return ae_emit_line(out, "    %s t0, %s\n", mnemonic, src) &&
                   ae_rv64_emit_store(out, "t0", left->text);
        }
        return ae_emit_line(out, "    %s %s, %s\n", mnemonic, left->text, src);
    }
    /* xori rd, rs, imm — used for boolean inversion */
    if (strcmp(mnemonic, "xori") == 0 || strcmp(mnemonic, "addi") == 0) {
        const char *src = left->text;
        const char *dest = left->text;

        if (left->kind == ASM_OPERAND_MEMORY) {
            if (!ae_rv64_emit_load(out, "t0", left->text)) {
                return false;
            }
            src = "t0";
            dest = "t0";
        }
        if (!ae_rv64_emit_immediate_op(out, mnemonic, dest, src, right->text)) {
            return false;
        }
        if (left->kind == ASM_OPERAND_MEMORY) {
            return ae_rv64_emit_store(out, "t0", left->text);
        }
        return true;
    }
    if (strcmp(mnemonic, "lea") == 0) {
        /* lea Xd, frame/spill/helper → compute address using sub from FP */
        if (right->kind == ASM_OPERAND_MEMORY) {
            if (left->kind == ASM_OPERAND_MEMORY) {
                return ae_rv64_emit_address(out, "t6", right->text) &&
                       ae_rv64_emit_store(out, "t6", left->text);
            }
            return ae_rv64_emit_address(out, left->text, right->text);
        }
        /* Fallback: mov */
        return ae_rv64_emit_mov(out, left, right);
    }
    /* mvn → not (ARM64 mnemonic remapping) */
    if (strcmp(mnemonic, "mvn") == 0) {
        const char *src = ae_rv64_value_register(out, right, "t0");

        if (!src) {
            return false;
        }
        if (left->kind == ASM_OPERAND_MEMORY) {
            return ae_emit_line(out, "    not t0, %s\n", src) &&
                   ae_rv64_emit_store(out, "t0", left->text);
        }
        return ae_emit_line(out, "    not %s, %s\n", left->text, src);
    }
    /* Generic two-operand fallback */
    return ae_emit_line(out, "    %s %s, %s\n", mnemonic, left->text, right->text);
}

/* ------------------------------------------------------------------ */
/*  RV64 floating point (D extension). F0/F1 are ft0/ft1; t6 is        */
/*  scratch. See AeFloatOp in asm_emit_internal.h.                      */
/* ------------------------------------------------------------------ */

bool ae_emit_float_instruction_riscv64(FILE *out, AeFloatOp op,
                                       int register_index, const AsmOperand *operand) {
    const char *fp = register_index == 0 ? "ft0" : "ft1";
    const char *reg = NULL;

    if (op == AE_FP_LOAD || op == AE_FP_CONV_S || op == AE_FP_CONV_U) {
        if (operand->kind == ASM_OPERAND_REGISTER) {
            reg = operand->text;
        } else {
            char scratch_name[] = "t6";
            AsmOperand scratch;
            AsmOperand source = *operand;

            scratch.text = scratch_name;
            scratch.kind = ASM_OPERAND_REGISTER;
            if (!ae_rv64_emit_mov(out, &scratch, &source)) {
                ae_set_error("the riscv64 backend cannot use '%s' as a floating-point operand",
                             operand->text ? operand->text : "?");
                return false;
            }
            reg = "t6";
        }
    } else if (operand) {
        if (operand->kind != ASM_OPERAND_REGISTER) {
            ae_set_error("the riscv64 backend needs a register for the result of a floating-point operation, not '%s'",
                         operand->text ? operand->text : "?");
            return false;
        }
        reg = operand->text;
    }

    switch (op) {
    case AE_FP_LOAD:    return ae_emit_line(out, "    fmv.d.x %s, %s\n", fp, reg);
    case AE_FP_CONV_S:  return ae_emit_line(out, "    fcvt.d.l %s, %s\n", fp, reg);
    case AE_FP_CONV_U:  return ae_emit_line(out, "    fcvt.d.lu %s, %s\n", fp, reg);
    case AE_FP_ADD:     return ae_emit_line(out, "    fadd.d ft0, ft0, ft1\n");
    case AE_FP_SUB:     return ae_emit_line(out, "    fsub.d ft0, ft0, ft1\n");
    case AE_FP_MUL:     return ae_emit_line(out, "    fmul.d ft0, ft0, ft1\n");
    case AE_FP_DIV:     return ae_emit_line(out, "    fdiv.d ft0, ft0, ft1\n");
    case AE_FP_NEG:     return ae_emit_line(out, "    fneg.d ft0, ft0\n");
    case AE_FP_ROUND32: return ae_emit_line(out, "    fcvt.s.d ft0, ft0\n    fcvt.d.s ft0, ft0\n");
    case AE_FP_STORE:   return ae_emit_line(out, "    fmv.x.d %s, ft0\n", reg);
    case AE_FP_EQ:      return ae_emit_line(out, "    feq.d %s, ft0, ft1\n", reg);
    case AE_FP_NE:      return ae_emit_line(out, "    feq.d %s, ft0, ft1\n    xori %s, %s, 1\n", reg, reg, reg);
    case AE_FP_LT:      return ae_emit_line(out, "    flt.d %s, ft0, ft1\n", reg);
    case AE_FP_LE:      return ae_emit_line(out, "    fle.d %s, ft0, ft1\n", reg);
    case AE_FP_GT:      return ae_emit_line(out, "    flt.d %s, ft1, ft0\n", reg);
    case AE_FP_GE:      return ae_emit_line(out, "    fle.d %s, ft1, ft0\n", reg);
    case AE_FP_TOINT_S:
    case AE_FP_TOINT_U: {
        /* fcvt saturates at the ends of the range, which is the language's
         * rule, but turns NaN into the largest value: the rule is 0. feq of
         * a value with itself is 0 only for NaN, which makes the mask. */
        const char *mask = strcmp(reg, "t6") == 0 ? "t5" : "t6";

        return ae_emit_line(out,
                            "    feq.d %s, ft0, ft0\n"
                            "    %s %s, ft0, rtz\n"
                            "    neg %s, %s\n"
                            "    and %s, %s, %s\n",
                            mask,
                            op == AE_FP_TOINT_S ? "fcvt.l.d" : "fcvt.lu.d", reg,
                            mask, mask,
                            reg, reg, mask);
    }
    }
    return false;
}
