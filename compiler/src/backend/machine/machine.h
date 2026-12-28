#ifndef CALYNDA_MACHINE_H
#define CALYNDA_MACHINE_H

#include "codegen.h"
#include "hir.h"
#include "runtime_abi.h"
#include "target.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include "diagnostic.h"

typedef struct MachineInstruction MachineInstruction;
typedef struct MachineBlock MachineBlock;
typedef struct MachineUnit MachineUnit;
typedef struct MachineFrameSlot MachineFrameSlot;
typedef struct MachineStaticArrayElement MachineStaticArrayElement;
typedef struct MachineStaticArrayObject MachineStaticArrayObject;
typedef struct MachineStaticArrayBinding MachineStaticArrayBinding;

typedef enum {
    MACHINE_STATIC_ARRAY_ELEMENT_WORD = 0,
    MACHINE_STATIC_ARRAY_ELEMENT_OBJECT
} MachineStaticArrayElementKind;

struct MachineStaticArrayElement {
    MachineStaticArrayElementKind kind;
    CalyndaRtWord                 word;
    size_t                        object_index;
};

struct MachineStaticArrayObject {
    MachineStaticArrayElement *elements;
    size_t                    element_count;
    /* runtime_abi_value_type_name of one element (a static string). */
    const char               *element_type_name;
};

struct MachineStaticArrayBinding {
    char   *global_name;
    size_t  object_index;
};

struct MachineFrameSlot {
    size_t       index;
    LirSlotKind  kind;
    char        *name;
    CheckedType  type;
    bool         is_final;
};

/* The instruction set: see machine_opcodes.def. */
typedef enum {
#define MACHINE_OPCODE(id, text) MACHINE_OP_##id,
#include "machine_opcodes.def"
#undef MACHINE_OPCODE
    MACHINE_OPCODE_COUNT
} MachineOpcode;

/* The mnemonic an opcode is written with. */
const char *machine_opcode_name(MachineOpcode opcode);
/* Finds the opcode for the first `length` bytes of `mnemonic`. */
bool machine_opcode_from_name(const char *mnemonic, size_t length, MachineOpcode *opcode);

/*
 * What an operand is. Back ends switch over this; none of them reads the
 * operand's spelling to find out.
 */
typedef enum {
    MACHINE_OPERAND_REGISTER = 0,    /* text: a register of the target */
    MACHINE_OPERAND_IMMEDIATE,       /* text: a decimal integer */
    MACHINE_OPERAND_FRAME,           /* text: the name of a frame slot */
    MACHINE_OPERAND_SPILL,           /* index: spill slot */
    MACHINE_OPERAND_HELPER,          /* index: helper slot */
    MACHINE_OPERAND_ARG_IN,          /* index: incoming stack argument */
    MACHINE_OPERAND_ARG_OUT,         /* index: outgoing stack argument */
    MACHINE_OPERAND_CAPTURE,         /* index: captured variable of a closure */
    MACHINE_OPERAND_GLOBAL,          /* text: a global's name; its storage */
    MACHINE_OPERAND_CODE,            /* text: a unit's name; its address as a value */
    MACHINE_OPERAND_SYMBOL,          /* text: a name passed to the runtime as bytes */
    MACHINE_OPERAND_TEXT,            /* text: quoted bytes */
    MACHINE_OPERAND_STRING,          /* text: quoted; a string object */
    MACHINE_OPERAND_TYPE_DESCRIPTOR, /* text: the descriptor's fields */
    MACHINE_OPERAND_TEMPLATE_TAG,    /* text: "text" or "value:<type>" */
    MACHINE_OPERAND_TYPE_TAG,        /* text: a type name; its runtime tag */
    MACHINE_OPERAND_BLOCK,           /* text: a block label of the same unit */
    MACHINE_OPERAND_CALL_TARGET,     /* text: a unit or runtime function to call */
    MACHINE_OPERAND_CONDITION        /* text: an AArch64 condition code */
} MachineOperandKind;

typedef struct {
    MachineOperandKind kind;
    char              *text;
    size_t             index;
} MachineOperand;

struct MachineInstruction {
    MachineOpcode   opcode;
    MachineOperand *operands;
    size_t          operand_count;
    /* The instruction as written in dumps, "<mnemonic> <operands>". */
    char *text;
};

bool machine_register_is_valid(TargetKind target, const char *name);
void machine_operands_free(MachineOperand *operands, size_t count);
/* Reads the operands of one instruction. On failure `problem` says why. */
bool machine_parse_operands(TargetKind target, MachineOpcode opcode,
                            const char *operand_text,
                            MachineOperand **operands_out, size_t *count_out,
                            char *problem, size_t problem_size);

struct MachineBlock {
    char               *label;
    MachineInstruction *instructions;
    size_t              instruction_count;
    size_t              instruction_capacity;
};

struct MachineUnit {
    LirUnitKind   kind;
    char         *name;
    CheckedType   return_type;
    bool          is_exported;
    bool          is_static;
    size_t        parameter_count;
    /* Static type of each parameter, for the closure signature. */
    CheckedType  *parameter_types;
    MachineFrameSlot *frame_slots;
    size_t        frame_slot_count;
    size_t        spill_slot_count;
    size_t        helper_slot_count;
    size_t        outgoing_stack_slot_count;
    MachineBlock *blocks;
    size_t        block_count;
    /* ASM unit fields */
    char         *asm_body;
    size_t        asm_body_length;
    /* Boot flag for START units */
    bool          is_boot;
};

typedef CalyndaDiagnostic MachineBuildError;

/* A thread_local top-level binding: its global name and the constant every
 * thread's copy starts with (the word as it is held at run time). */
typedef struct {
    char     *global_name;
    long long initial_bits;
} MachineThreadLocal;

typedef struct {
    CodegenTargetKind        target;
    const TargetDescriptor  *target_desc;
    MachineUnit             *units;
    size_t                   unit_count;
    MachineThreadLocal      *thread_locals;
    size_t                   thread_local_count;
    MachineStaticArrayObject *static_array_objects;
    size_t                    static_array_object_count;
    size_t                    static_array_object_capacity;
    MachineStaticArrayBinding *static_array_bindings;
    size_t                    static_array_binding_count;
    size_t                    static_array_binding_capacity;
    MachineBuildError        error;
    bool                     has_error;
} MachineProgram;

void machine_program_init(MachineProgram *program);
void machine_program_free(MachineProgram *program);

bool machine_build_program(MachineProgram *program,
                          const LirProgram *lir_program,
                          const CodegenProgram *codegen_program,
                          const HirProgram *hir_program);

const MachineBuildError *machine_get_error(const MachineProgram *program);
bool machine_format_error(const MachineBuildError *error,
                          char *buffer,
                          size_t buffer_size);

bool machine_dump_program(FILE *out, const MachineProgram *program);
char *machine_dump_program_to_string(const MachineProgram *program);

bool machine_program_has_boot(const MachineProgram *program);

#endif /* CALYNDA_MACHINE_H */