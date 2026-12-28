#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

/*
 * Turns a machine operand into the text one target's assembler takes. The
 * three targets agree on what every operand means and differ only in how it
 * is written, so there is one translation and the differences are the
 * functions below. The switch has no default: a new operand kind does not
 * compile until it is handled here.
 */

static TargetKind ae_target(const AsmEmitContext *context) {
    return context->program->target_desc->kind;
}

static char *ae_immediate_text(TargetKind target, const char *digits) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return ae_copy_text(digits);
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return ae_copy_format("#%s", digits);
    }
    return NULL;
}

static char *ae_immediate_value_text(TargetKind target, long long value) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return ae_copy_format("%lld", value);
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return ae_copy_format("#%lld", value);
    }
    return NULL;
}

/* A slot `offset` bytes below the frame pointer. */
static char *ae_local_slot_text(TargetKind target, size_t offset) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
        return ae_copy_format("QWORD PTR [rbp - %zu]", offset);
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return ae_copy_format("[x29, #-%zu]", offset);
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return ae_copy_format("-%zu(s0)", offset);
    }
    return NULL;
}

/* An argument the caller left on the stack. */
static char *ae_incoming_argument_text(TargetKind target, size_t index) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
        return ae_copy_format("QWORD PTR [rbp + %zu]", 16 + (index * 8));
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return ae_copy_format("[x29, #%zu]", 16 + (index * 8));
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return ae_copy_format("%zu(s0)", index * 8);
    }
    return NULL;
}

/* An argument this function leaves on the stack for a callee. */
static char *ae_outgoing_argument_text(TargetKind target, size_t index) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
        return ae_copy_format("QWORD PTR [rsp + %zu]", index * 8);
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return ae_copy_format("[sp, #%zu]", index * 8);
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return ae_copy_format("%zu(sp)", index * 8);
    }
    return NULL;
}

/* A captured variable, through the closure environment register. */
static char *ae_capture_text(TargetKind target, size_t index) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
        return ae_copy_format("QWORD PTR [r15 + %zu]", index * 8);
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return ae_copy_format("[x28, #%zu]", index * 8);
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return ae_copy_format("%zu(s11)", index * 8);
    }
    return NULL;
}

static bool ae_translate_global(TargetKind target, const AsmGlobalSymbol *symbol,
                                AsmOperand *operand) {
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
        /* x86-64 addresses a global in the instruction itself; a
         * thread_local is at a fixed offset from the thread pointer (fs). */
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = symbol->is_thread_local
            ? ae_copy_format("QWORD PTR fs:%s@tpoff", symbol->symbol)
            : ae_copy_format("QWORD PTR [rip + %s]", symbol->symbol);
        return operand->text != NULL;
    case TARGET_KIND_AARCH64_AAPCS_ELF:
    case TARGET_KIND_RISCV64_LP64D_ELF:
        /* The others need the address in a register first. */
        operand->kind = symbol->is_thread_local ? ASM_OPERAND_THREAD_LOCAL : ASM_OPERAND_GLOBAL;
        operand->text = ae_copy_text(symbol->symbol);
        return operand->text != NULL;
    }
    return false;
}

/* Functions the program calls by their own name: the runtime's, and libc's
 * allocator. Everything else is a unit of the program. */
static bool ae_is_external_function(const char *name) {
    return ae_starts_with(name, "__calynda_") ||
           strcmp(name, "malloc") == 0 ||
           strcmp(name, "calloc") == 0 ||
           strcmp(name, "realloc") == 0 ||
           strcmp(name, "free") == 0;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch-enum"
bool ae_translate_machine_operand(AsmEmitContext *context,
                                  const MachineUnit *unit,
                                  const AsmUnitLayout *layout,
                                  const MachineOperand *source,
                                  bool destination,
                                  AsmOperand *operand) {
    TargetKind target;

    if (!context || !unit || !layout || !source || !operand) {
        return false;
    }
    memset(operand, 0, sizeof(*operand));
    target = ae_target(context);

    switch (source->kind) {
    case MACHINE_OPERAND_REGISTER:
        operand->kind = ASM_OPERAND_REGISTER;
        operand->text = ae_copy_text(source->text);
        break;

    case MACHINE_OPERAND_IMMEDIATE:
        operand->kind = ASM_OPERAND_IMMEDIATE;
        operand->text = ae_immediate_text(target, source->text);
        break;

    case MACHINE_OPERAND_FRAME: {
        const MachineFrameSlot *slot = ae_find_frame_slot(unit, source->text);

        if (!slot) {
            ae_set_error("unit '%s' has no frame slot '%s'", unit->name, source->text);
            return false;
        }
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = ae_local_slot_text(target, ae_frame_slot_offset(layout, slot->index));
        break;
    }

    case MACHINE_OPERAND_SPILL:
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = ae_local_slot_text(target,
                                           ae_spill_slot_offset(layout, unit, source->index));
        break;

    case MACHINE_OPERAND_HELPER:
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = ae_local_slot_text(target,
                                           ae_helper_slot_offset(layout, unit, source->index));
        break;

    case MACHINE_OPERAND_ARG_IN:
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = ae_incoming_argument_text(target, source->index);
        break;

    case MACHINE_OPERAND_ARG_OUT:
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = ae_outgoing_argument_text(target, source->index);
        break;

    case MACHINE_OPERAND_CAPTURE:
        operand->kind = ASM_OPERAND_MEMORY;
        operand->text = ae_capture_text(target, source->index);
        break;

    case MACHINE_OPERAND_GLOBAL: {
        AsmGlobalSymbol *symbol = ae_ensure_global_symbol(context, source->text, destination);

        return symbol && ae_translate_global(target, symbol, operand);
    }

    case MACHINE_OPERAND_CODE: {
        const MachineUnit *referenced_unit = ae_find_program_unit(context, source->text);

        operand->kind = ASM_OPERAND_ADDRESS;
        /* A unit used as a value is entered through its closure wrapper. */
        if (referenced_unit && ae_unit_needs_closure_wrapper(context, referenced_unit)) {
            operand->text = ae_closure_wrapper_symbol_name(source->text);
        } else {
            AsmUnitSymbol *symbol = ae_ensure_unit_symbol(context, source->text);

            if (!symbol) {
                return false;
            }
            operand->text = ae_copy_text(symbol->symbol);
        }
        break;
    }

    case MACHINE_OPERAND_SYMBOL: {
        AsmByteLiteral *literal = ae_ensure_byte_literal(context, source->text,
                                                         strlen(source->text), "sym");

        if (!literal) {
            return false;
        }
        operand->kind = ASM_OPERAND_ADDRESS;
        operand->text = ae_copy_text(literal->label);
        break;
    }

    case MACHINE_OPERAND_TEXT:
    case MACHINE_OPERAND_STRING: {
        char *decoded = NULL;
        size_t decoded_length = 0;
        const char *label = NULL;

        if (!ae_decode_quoted_text(source->text, &decoded, &decoded_length)) {
            ae_set_error("malformed literal %s in unit '%s'", source->text, unit->name);
            return false;
        }
        if (source->kind == MACHINE_OPERAND_TEXT) {
            AsmByteLiteral *literal = ae_ensure_byte_literal(context, decoded,
                                                             decoded_length, "txt");

            label = literal ? literal->label : NULL;
        } else {
            AsmStringObjectLiteral *literal = ae_ensure_string_literal(context, decoded,
                                                                       decoded_length);

            label = literal ? literal->object_label : NULL;
        }
        free(decoded);
        if (!label) {
            return false;
        }
        operand->kind = ASM_OPERAND_ADDRESS;
        operand->text = ae_copy_text(label);
        break;
    }

    case MACHINE_OPERAND_TYPE_DESCRIPTOR: {
        AsmTypeDescriptorLiteral *literal =
            ae_ensure_type_descriptor_literal(context, source->text);

        if (!literal) {
            return false;
        }
        operand->kind = ASM_OPERAND_ADDRESS;
        operand->text = ae_copy_text(literal->descriptor_label);
        break;
    }

    case MACHINE_OPERAND_TEMPLATE_TAG:
        operand->kind = ASM_OPERAND_IMMEDIATE;
        operand->text = ae_immediate_value_text(target,
                                                ae_runtime_template_tag_value(source->text));
        break;

    case MACHINE_OPERAND_TYPE_TAG:
        operand->kind = ASM_OPERAND_IMMEDIATE;
        operand->text = ae_immediate_value_text(target,
                                                ae_runtime_type_tag_value(source->text));
        break;

    case MACHINE_OPERAND_BLOCK: {
        AsmUnitSymbol *symbol = ae_ensure_unit_symbol(context, unit->name);

        if (!symbol) {
            return false;
        }
        operand->kind = ASM_OPERAND_BRANCH_LABEL;
        operand->text = ae_copy_format(".L%s_%s", symbol->symbol, source->text);
        break;
    }

    case MACHINE_OPERAND_CALL_TARGET:
        operand->kind = ASM_OPERAND_CALL_TARGET;
        if (ae_is_external_function(source->text)) {
            operand->text = ae_copy_text(source->text);
        } else {
            AsmUnitSymbol *symbol = ae_ensure_unit_symbol(context, source->text);

            if (!symbol) {
                return false;
            }
            operand->text = ae_copy_text(symbol->symbol);
        }
        break;

    case MACHINE_OPERAND_CONDITION:
        ae_set_error("condition code '%s' was used as a value in unit '%s'",
                     source->text, unit->name);
        return false;
    }

    return operand->text != NULL;
}
#pragma GCC diagnostic pop
