#ifndef ASM_EMIT_INTERNAL_H
#define ASM_EMIT_INTERNAL_H

#include "asm_emit.h"
#include "machine.h"
#include "runtime.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include "support.h"

typedef enum {
    ASM_OPERAND_REGISTER = 0,
    ASM_OPERAND_IMMEDIATE,
    ASM_OPERAND_MEMORY,
    ASM_OPERAND_ADDRESS,
    /* AArch64 and RISC-V: a global variable, named by its symbol. Reading
     * it loads the value stored there; ASM_OPERAND_ADDRESS, by contrast, is
     * the address of a label. (x86-64 uses a rip-relative MEMORY operand.) */
    ASM_OPERAND_GLOBAL,
    /* AArch64 and RISC-V: a thread_local variable, addressed off the thread
     * pointer. (x86-64 uses an fs-relative MEMORY operand.) */
    ASM_OPERAND_THREAD_LOCAL,
    ASM_OPERAND_BRANCH_LABEL,
    ASM_OPERAND_CALL_TARGET
} AsmOperandKind;

typedef struct {
    char          *text;
    AsmOperandKind kind;
} AsmOperand;

typedef struct {
    char *name;
    char *symbol;
} AsmUnitSymbol;

typedef struct {
    char *name;
    char *symbol;
    bool  has_store;
    /* A thread_local binding: lives in .tdata, one copy per thread. */
    bool      is_thread_local;
    long long initial_bits;
} AsmGlobalSymbol;

typedef struct {
    char *text;
    size_t length;
    char *label;
} AsmByteLiteral;

typedef struct {
    char *text;
    size_t length;
    char *bytes_label;
    char *object_label;
} AsmStringObjectLiteral;

typedef struct {
    char             *encoded;
    size_t            generic_param_count;
    CalyndaRtTypeTag *generic_param_tags;
    size_t            variant_count;
    char             *name_label;
    char            **variant_name_labels;
    CalyndaRtTypeTag *variant_payload_tags;
    char             *generic_tags_label;
    char             *variant_names_label;
    char             *variant_tags_label;
    char             *descriptor_label;
} AsmTypeDescriptorLiteral;

typedef struct {
    bool   saves_r12;
    bool   saves_r13;
    bool   preserves_r10;
    bool   preserves_r11;
    bool   has_calls;
    size_t saved_reg_words;
    size_t frame_words;
    size_t spill_words;
    size_t helper_words;
    size_t call_preserve_words;
    size_t alignment_pad_words;
    size_t outgoing_words;
    size_t total_local_words;
} AsmUnitLayout;

typedef struct {
    const MachineProgram *program;
    AsmUnitSymbol        *unit_symbols;
    size_t                unit_symbol_count;
    size_t                unit_symbol_capacity;
    bool                 *reachable_units;
    /* Units some instruction takes the address of (a `code(name)` operand)
     * to build a closure: these need a closure wrapper. */
    bool                 *closure_units;
    AsmGlobalSymbol      *global_symbols;
    size_t                global_symbol_count;
    size_t                global_symbol_capacity;
    AsmByteLiteral       *byte_literals;
    size_t                byte_literal_count;
    size_t                byte_literal_capacity;
    AsmStringObjectLiteral *string_literals;
    size_t                 string_literal_count;
    size_t                 string_literal_capacity;
    AsmTypeDescriptorLiteral *type_descriptors;
    size_t                   type_descriptor_count;
    size_t                   type_descriptor_capacity;
    size_t                next_label_id;
} AsmEmitContext;

/* aarch64/asm_emit_helpers_aarch64.c */
bool ae_arm64_emit_frame_address(FILE *out, const char *reg, size_t offset_below_fp);
bool ae_arm64_emit_frame_mem(FILE *out, const char *op, const char *reg, size_t offset_below_fp);
bool ae_arm64_emit_mem(FILE *out, const char *op, const char *reg, const char *memory_text);
bool ae_arm64_emit_adjust_sp(FILE *out, const char *op, size_t bytes);
bool ae_arm64_emit_divcheck(FILE *out, const AsmOperand *divisor, size_t label_id);
bool ae_arm64_emit_msub(FILE *out, const AsmOperand *dest, const AsmOperand *rm,
                        const AsmOperand *rn, const AsmOperand *ra);

/* asm_emit_helpers.c */
void ae_clear_error(void);
/* Records the first emission error; later ones are ignored. */
void ae_set_error(const char *format, ...);
/* True for operand text shaped like `name(...)`: a literal or pseudo-operand
 * form, never the name of a compilation unit. */
char *ae_copy_text(const char *text);
char *ae_copy_text_n(const char *text, size_t length);
char *ae_copy_format(const char *format, ...);
char *ae_sanitize_symbol(const char *name);
bool ae_starts_with(const char *text, const char *prefix);
bool ae_decode_quoted_text(const char *quoted, char **decoded, size_t *decoded_length);

/* asm_emit_symbols.c */
AsmUnitSymbol *ae_ensure_unit_symbol(AsmEmitContext *context, const char *name);
AsmGlobalSymbol *ae_ensure_global_symbol(AsmEmitContext *context, const char *name, bool has_store);
const MachineUnit *ae_find_program_unit(const AsmEmitContext *context, const char *name);
bool ae_is_unit_reachable(const AsmEmitContext *context, size_t unit_index);
bool ae_has_global_symbol(const AsmEmitContext *context, const char *name);
bool ae_is_static_array_binding_reachable(const AsmEmitContext *context,
                                          const MachineStaticArrayBinding *binding);
AsmByteLiteral *ae_ensure_byte_literal(AsmEmitContext *context, const char *text, size_t length, const char *prefix);
AsmStringObjectLiteral *ae_ensure_string_literal(AsmEmitContext *context, const char *text, size_t length);
bool ae_parse_variant_spec(char *spec, char **name_out, CalyndaRtTypeTag *tag_out);
bool ae_emit_type_tag_array(FILE *out, const char *label, const CalyndaRtTypeTag *tags, size_t count);
char *ae_closure_wrapper_symbol_name(const char *unit_name);
/*
 * A closure's entry point is a wrapper that unpacks the argument array and
 * calls the unit. Every lambda has one. A top-level or assembly function
 * gets one only if the program uses it as a value.
 */
bool ae_unit_needs_closure_wrapper(const AsmEmitContext *context, const MachineUnit *unit);
bool ae_emit_closure_signature(FILE *out, const MachineUnit *unit);

/*
 * Floating-point pseudo-instructions.
 *
 * A float lives in an ordinary 64-bit word as the bit pattern of a double
 * (a float32 is a double that holds a value float32 can represent), so it
 * moves through registers, frame slots, arrays and calls like an integer.
 * Arithmetic happens in two floating-point scratch registers, F0 and F1,
 * which never hold a value from one statement to the next:
 *
 *     fp.load0 X / fp.load1 X      F0/F1 = the double whose bits are X
 *     fp.conv0_s X / fp.conv1_s X  F0/F1 = the signed 64-bit integer X
 *     fp.conv0_u X / fp.conv1_u X  F0/F1 = the unsigned 64-bit integer X
 *     fp.add  fp.sub  fp.mul  fp.div   F0 = F0 op F1
 *     fp.neg                       F0 = -F0
 *     fp.round32                   F0 = F0 rounded to float32 precision
 *     fp.store R                   R = the bits of F0
 *     fp.eq/ne/lt/le/gt/ge R       R = 1 if F0 op F1, else 0 (false on NaN,
 *                                  except ne)
 *     fp.toint_s R / fp.toint_u R  R = F0 truncated towards zero
 */
typedef enum {
    AE_FP_LOAD, AE_FP_CONV_S, AE_FP_CONV_U,
    AE_FP_ADD, AE_FP_SUB, AE_FP_MUL, AE_FP_DIV,
    AE_FP_NEG, AE_FP_ROUND32, AE_FP_STORE,
    AE_FP_EQ, AE_FP_NE, AE_FP_LT, AE_FP_LE, AE_FP_GT, AE_FP_GE,
    AE_FP_TOINT_S, AE_FP_TOINT_U
} AeFloatOp;

/* True if `instruction_text` is a floating-point pseudo-instruction.
 * `*operand_text` points at its operand, or is NULL if it takes none. */
bool ae_parse_float_instruction(const char *instruction_text,
                                AeFloatOp *op,
                                int *register_index,
                                const char **operand_text);
bool ae_emit_float_instruction(AsmEmitContext *context, FILE *out, AeFloatOp op,
                               int register_index, const AsmOperand *operand);
bool ae_emit_float_instruction_aarch64(FILE *out, AeFloatOp op,
                                       int register_index, const AsmOperand *operand);
bool ae_emit_float_instruction_riscv64(FILE *out, AeFloatOp op,
                                       int register_index, const AsmOperand *operand);
const MachineFrameSlot *ae_find_frame_slot(const MachineUnit *unit, const char *name);
size_t ae_frame_slot_offset(const AsmUnitLayout *layout, size_t slot_index);
size_t ae_spill_slot_offset(const AsmUnitLayout *layout, const MachineUnit *unit, size_t spill_index);
size_t ae_helper_slot_offset(const AsmUnitLayout *layout, const MachineUnit *unit, size_t helper_index);
size_t ae_call_preserve_offset(const AsmUnitLayout *layout, const MachineUnit *unit, size_t preserve_index);

/* asm_emit_operand.c */
AsmUnitLayout ae_compute_unit_layout(const MachineUnit *unit);

/* asm_emit_operand_ext.c */
/* Writes a machine operand the way the program's target spells it. */
bool ae_translate_machine_operand(AsmEmitContext *context, const MachineUnit *unit, const AsmUnitLayout *layout, const MachineOperand *source, bool destination, AsmOperand *operand);
void ae_free_operand(AsmOperand *operand);
bool ae_write_operand(FILE *out, const AsmOperand *operand);
long long ae_runtime_type_tag_value(const char *type_name);
long long ae_runtime_template_tag_value(const char *tag_text);

/* asm_emit_type_desc.c */
AsmTypeDescriptorLiteral *ae_ensure_type_descriptor_literal(AsmEmitContext *context, const char *encoded);
bool ae_emit_type_descriptors(FILE *out, const AsmEmitContext *context);

/* asm_emit.c (emit utilities in main file) */
bool ae_emit_line(FILE *out, const char *format, ...);
bool ae_emit_two_operand(FILE *out, const char *mnemonic, AsmOperand *destination, AsmOperand *source);
bool ae_emit_setcc(FILE *out, const char *mnemonic, AsmOperand *destination);
bool ae_emit_shift(FILE *out, const char *mnemonic, AsmOperand *destination, AsmOperand *source);
bool ae_emit_div(FILE *out, const char *mnemonic, AsmOperand *source, size_t label_id);

/* asm_emit_opcodes.c */
typedef enum {
    AE_OPCODE_NATIVE,   /* an instruction of this target, possibly spelled differently */
    AE_OPCODE_PSEUDO,   /* expanded into this target's instructions */
    AE_OPCODE_FOREIGN   /* another target's instruction; reaching this back end is a compiler bug */
} AeOpcodeRole;
AeOpcodeRole ae_x86_64_opcode_role(MachineOpcode opcode);
AeOpcodeRole ae_aarch64_opcode_role(MachineOpcode opcode);
AeOpcodeRole ae_riscv64_opcode_role(MachineOpcode opcode);
/* False, with the error set, if `role` is AE_OPCODE_FOREIGN. */
bool ae_check_opcode_role(const char *target_name, AeOpcodeRole role, const MachineInstruction *instruction);

/* asm_emit_instr.c */
bool ae_emit_machine_instruction(AsmEmitContext *context, FILE *out, const MachineUnit *unit, const AsmUnitLayout *layout, size_t unit_index, size_t block_index, size_t instruction_index, const MachineInstruction *instruction);

/* asm_emit_instr_aarch64.c */
bool ae_emit_machine_instruction_aarch64(AsmEmitContext *context, FILE *out, const MachineUnit *unit, const AsmUnitLayout *layout, size_t unit_index, size_t block_index, size_t instruction_index, const MachineInstruction *instruction);
AsmUnitLayout ae_compute_unit_layout_aarch64(const MachineUnit *unit);

/* asm_emit_entry_aarch64.c */
bool ae_emit_program_entry_glue_aarch64(AsmEmitContext *context, FILE *out);

/* asm_emit_instr_riscv64.c */
bool ae_emit_machine_instruction_riscv64(AsmEmitContext *context, FILE *out, const MachineUnit *unit, const AsmUnitLayout *layout, size_t unit_index, size_t block_index, size_t instruction_index, const MachineInstruction *instruction);
bool ae_rv64_emit_address(FILE *out, const char *dest_reg, const char *memory_text);
bool ae_rv64_emit_load(FILE *out, const char *dest_reg, const char *memory_text);
bool ae_rv64_emit_store(FILE *out, const char *src_reg, const char *memory_text);
bool ae_rv64_emit_stack_adjust(FILE *out, long long delta);

/* asm_emit_operand_riscv64.c */
AsmUnitLayout ae_compute_unit_layout_riscv64(const MachineUnit *unit);

/* asm_emit_entry_riscv64.c */
bool ae_emit_program_entry_glue_riscv64(AsmEmitContext *context, FILE *out);
bool ae_emit_closure_wrapper_riscv64(AsmEmitContext *context, FILE *out, const MachineUnit *unit);

/* asm_emit_sections.c */
bool ae_emit_unit_text(AsmEmitContext *context, FILE *out, size_t unit_index, const MachineUnit *unit);
bool ae_emit_rodata(FILE *out, const AsmEmitContext *context);
bool ae_emit_data(FILE *out, const AsmEmitContext *context);
bool ae_emit_thread_local_data(FILE *out, const AsmEmitContext *context);

/* asm_emit_entry.c */
bool ae_emit_program_entry_glue(AsmEmitContext *context, FILE *out);

bool ae_parse_extend_mnemonic(const char *mnemonic, bool *is_signed, int *bits);
bool ae_x86_subregister(const char *reg64, int bits, char *buffer, size_t buffer_size);

#endif
