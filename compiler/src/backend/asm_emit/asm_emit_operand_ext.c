#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>


void ae_free_operand(AsmOperand *operand) {
    if (!operand) {
        return;
    }
    free(operand->text);
    memset(operand, 0, sizeof(*operand));
}

bool ae_write_operand(FILE *out, const AsmOperand *operand) {
    if (!out || !operand || !operand->text) {
        return false;
    }
    switch (operand->kind) {
    case ASM_OPERAND_IMMEDIATE:
        return fprintf(out, "%s", operand->text) >= 0;
    case ASM_OPERAND_ADDRESS:
        return fprintf(out, "OFFSET FLAT:%s", operand->text) >= 0;
    default:
        return fprintf(out, "%s", operand->text) >= 0;
    }
}

/*
 * The runtime tag for a static type name as the machine layer writes it:
 * a tag name from types.def, or any array type.
 */
long long ae_runtime_type_tag_value(const char *type_name) {
    CalyndaRtTypeTag tag;

    if (!type_name) {
        return CALYNDA_RT_TYPE_RAW_WORD;
    }
    /* Any array type, sized or not, is an array object at run time. */
    if (strchr(type_name, '[') != NULL) {
        return CALYNDA_RT_TYPE_ARRAY;
    }
    if (strcmp(type_name, "<external>") == 0) {
        return CALYNDA_RT_TYPE_EXTERNAL;
    }
    return calynda_type_tag_from_name(type_name, &tag) ? tag : CALYNDA_RT_TYPE_RAW_WORD;
}

/* Template part tags: "text", "value", or "value:<type name>". */
long long ae_runtime_template_tag_value(const char *tag_text) {
    if (!tag_text || strcmp(tag_text, "text") == 0) {
        return CALYNDA_RT_TEMPLATE_TAG_TEXT;
    }
    if (strncmp(tag_text, "value:", 6) == 0) {
        return CALYNDA_RT_TEMPLATE_TAG_TYPED_BASE + ae_runtime_type_tag_value(tag_text + 6);
    }
    return CALYNDA_RT_TEMPLATE_TAG_VALUE;
}

/* ------------------------------------------------------------------ */
/*  x86_64 floating point (SSE2). F0/F1 are xmm0/xmm1; rax and rcx are   */
/*  scratch. See AeFloatOp in asm_emit_internal.h.                      */
/* ------------------------------------------------------------------ */

bool ae_emit_float_instruction(AsmEmitContext *context, FILE *out, AeFloatOp op,
                               int register_index, const AsmOperand *operand) {
    const char *fp = register_index == 0 ? "xmm0" : "xmm1";
    const char *text = operand ? operand->text : NULL;
    size_t label;

    if (operand &&
        (op == AE_FP_STORE || op >= AE_FP_EQ) &&
        operand->kind != ASM_OPERAND_REGISTER) {
        ae_set_error("the x86_64 backend needs a register for the result of a floating-point operation, not '%s'",
                     text ? text : "?");
        return false;
    }

    switch (op) {
    case AE_FP_LOAD:
        return ae_emit_line(out, "    mov rax, %s\n    movq %s, rax\n", text, fp);
    case AE_FP_CONV_S:
        return ae_emit_line(out, "    mov rax, %s\n    cvtsi2sd %s, rax\n", text, fp);
    case AE_FP_CONV_U:
        /* cvtsi2sd is signed: halve a value with the top bit set, keeping
         * the lost bit for rounding, convert, and double. */
        label = context->next_label_id++;
        return ae_emit_line(out,
                            "    mov rax, %s\n"
                            "    test rax, rax\n"
                            "    js .Lcalynda_fpu_big_%zu\n"
                            "    cvtsi2sd %s, rax\n"
                            "    jmp .Lcalynda_fpu_done_%zu\n"
                            ".Lcalynda_fpu_big_%zu:\n"
                            "    mov rcx, rax\n"
                            "    shr rcx, 1\n"
                            "    and eax, 1\n"
                            "    or rcx, rax\n"
                            "    cvtsi2sd %s, rcx\n"
                            "    addsd %s, %s\n"
                            ".Lcalynda_fpu_done_%zu:\n",
                            text, label, fp, label, label, fp, fp, fp, label);
    case AE_FP_ADD:     return ae_emit_line(out, "    addsd xmm0, xmm1\n");
    case AE_FP_SUB:     return ae_emit_line(out, "    subsd xmm0, xmm1\n");
    case AE_FP_MUL:     return ae_emit_line(out, "    mulsd xmm0, xmm1\n");
    case AE_FP_DIV:     return ae_emit_line(out, "    divsd xmm0, xmm1\n");
    case AE_FP_NEG:
        return ae_emit_line(out,
                            "    movabs rax, 0x8000000000000000\n"
                            "    movq xmm1, rax\n"
                            "    xorpd xmm0, xmm1\n");
    case AE_FP_ROUND32:
        return ae_emit_line(out, "    cvtsd2ss xmm0, xmm0\n    cvtss2sd xmm0, xmm0\n");
    case AE_FP_STORE:
        return ae_emit_line(out, "    movq %s, xmm0\n", text);
    case AE_FP_EQ:
        return ae_emit_line(out, "    cmpeqsd xmm0, xmm1\n    movq %s, xmm0\n    and %s, 1\n", text, text);
    case AE_FP_NE:
        return ae_emit_line(out, "    cmpneqsd xmm0, xmm1\n    movq %s, xmm0\n    and %s, 1\n", text, text);
    case AE_FP_LT:
        return ae_emit_line(out, "    cmpltsd xmm0, xmm1\n    movq %s, xmm0\n    and %s, 1\n", text, text);
    case AE_FP_LE:
        return ae_emit_line(out, "    cmplesd xmm0, xmm1\n    movq %s, xmm0\n    and %s, 1\n", text, text);
    case AE_FP_GT:
        return ae_emit_line(out, "    cmpltsd xmm1, xmm0\n    movq %s, xmm1\n    and %s, 1\n", text, text);
    case AE_FP_GE:
        return ae_emit_line(out, "    cmplesd xmm1, xmm0\n    movq %s, xmm1\n    and %s, 1\n", text, text);
    /*
     * Float to integer truncates towards zero. A value past either end of
     * the 64-bit range takes that end, and NaN becomes 0: the same on every
     * target and the same as the runtime's conversion of an untyped value.
     * cvttsd2si instead answers 0x8000000000000000 for all three cases, so
     * that answer is sorted out afterwards. The result is built in rax.
     */
    case AE_FP_TOINT_S:
        label = context->next_label_id++;
        return ae_emit_line(out,
                            "    cvttsd2si rax, xmm0\n"
                            "    movabs rcx, 0x8000000000000000\n"
                            "    cmp rax, rcx\n"
                            "    jne .Lcalynda_fpt_done_%zu\n"
                            "    xorpd xmm1, xmm1\n"
                            "    ucomisd xmm0, xmm1\n"
                            "    jp .Lcalynda_fpt_nan_%zu\n"
                            "    jb .Lcalynda_fpt_done_%zu\n"
                            "    dec rax\n"
                            "    jmp .Lcalynda_fpt_done_%zu\n"
                            ".Lcalynda_fpt_nan_%zu:\n"
                            "    xor eax, eax\n"
                            ".Lcalynda_fpt_done_%zu:\n"
                            "    mov %s, rax\n",
                            label, label, label, label, label, label, text);
    case AE_FP_TOINT_U:
        /* cvttsd2si is signed: values from 2^63 up are converted after
         * subtracting 2^63, and the top bit is put back. From 2^64 up that
         * still overflows, which leaves the sign bit set. */
        label = context->next_label_id++;
        return ae_emit_line(out,
                            "    xorpd xmm1, xmm1\n"
                            "    xor eax, eax\n"
                            "    ucomisd xmm0, xmm1\n"
                            "    jp .Lcalynda_fpt_done_%zu\n"
                            "    jbe .Lcalynda_fpt_done_%zu\n"
                            "    movabs rax, 0x43E0000000000000\n"
                            "    movq xmm1, rax\n"
                            "    ucomisd xmm0, xmm1\n"
                            "    jae .Lcalynda_fpt_big_%zu\n"
                            "    cvttsd2si rax, xmm0\n"
                            "    jmp .Lcalynda_fpt_done_%zu\n"
                            ".Lcalynda_fpt_big_%zu:\n"
                            "    subsd xmm0, xmm1\n"
                            "    cvttsd2si rax, xmm0\n"
                            "    btc rax, 63\n"
                            "    jnc .Lcalynda_fpt_done_%zu\n"
                            "    mov rax, -1\n"
                            ".Lcalynda_fpt_done_%zu:\n"
                            "    mov %s, rax\n",
                            label, label, label, label, label, label, label, text);
    }
    return false;
}
