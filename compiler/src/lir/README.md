# Low-Level Intermediate Representation (LIR)

## Overview

The LIR is the third and final intermediate representation before native code generation. It is built from MIR one unit at a time and keeps the same basic-block structure. It is target-independent and performs no optimization passes.

## Purpose

- Lower MIR to a form that maps directly onto frame slots and virtual registers
- Assign every MIR local (parameter, local, capture, synthetic) to a slot
- Turn MIR temporaries into virtual registers
- Make the calling convention explicit: incoming arguments and captures are stored into slots at the start of the entry block, and outgoing arguments are separate instructions before a call
- Carry `asm` unit bodies and the `boot` flag through unchanged for the backend

## Key Components

### Files

- **lir.c/h**: LIR program structure and public API (init, free, build, errors)
- **lir_instr_types.h**: Slot, operand and instruction types
- **lir_internal.h**: Internal build context and helper declarations
- **lir_lower.c**: Lowering driver (MIR unit, block and terminator → LIR)
- **lir_lower_instr.c**: Instruction lowering
- **lir_lower_instr_ext.c**: Lowering of the remaining instruction kinds
- **lir_lower_instr_stores.c**: Store lowering (slot, global, index, member)
- **lir_helpers.c**: Error reporting, operand conversion from MIR values, append helpers
- **lir_memory.c**: Growth and free functions for LIR data
- **lir_dump.c**, **lir_dump_instr.c**, **lir_dump_helpers.c**, **lir_dump_internal.h**: Text dump of a LIR program

## Key Concepts

### Slots

Every MIR local becomes a slot. The slot kinds mirror the MIR local kinds:

```c
typedef enum {
    LIR_SLOT_PARAMETER = 0,
    LIR_SLOT_LOCAL,
    LIR_SLOT_CAPTURE,
    LIR_SLOT_SYNTHETIC
} LirSlotKind;
```

A slot records its name, symbol, checked type, whether it is `final`, and its index in the unit.

### Operands

An operand is a virtual register, a slot, a global name, or a literal, and always carries its checked type:

```c
typedef struct {
    LirOperandKind kind;   /* VREG, SLOT, GLOBAL or LITERAL */
    CheckedType    type;
    union {
        size_t vreg_index;
        size_t slot_index;
        char  *global_name;
        struct {
            AstLiteralKind kind;
            char          *text;
            bool           bool_value;
        } literal;
    } as;
} LirOperand;
```

Virtual registers are assigned to physical registers or spill slots later, in the codegen phase.

### Calling Convention Preparation

- The entry block of each unit begins with one `LIR_INSTR_INCOMING_CAPTURE` per capture slot and one `LIR_INSTR_INCOMING_ARG` per parameter slot.
- Each call argument is emitted as a `LIR_INSTR_OUTGOING_ARG` with its argument index; the `LIR_INSTR_CALL` that follows records only the callee and the argument count.
- Which physical registers carry arguments is decided by the backend, not here.

## Data Structures

### LIR Unit

```c
struct LirUnit {
    LirUnitKind    kind;        /* START, BINDING, INIT, LAMBDA or ASM */
    char          *name;
    const Symbol  *symbol;
    CheckedType    return_type;
    LirSlot       *slots;
    size_t         slot_count;
    size_t         capture_count;
    size_t         parameter_count;
    size_t         virtual_register_count;
    LirBasicBlock *blocks;
    size_t         block_count;
    char          *asm_body;    /* ASM units only */
    size_t         asm_body_length;
    bool           is_boot;     /* START units only */
    /* capacity fields omitted */
};
```

### LIR Instruction

`LirInstruction` is a tagged union: a `LirInstructionKind` and one payload struct per kind. The kinds are incoming argument, incoming capture, outgoing argument, binary, unary, closure, call, cast, member load, index load, array literal, template, store to slot / global / index / member, union new / get tag / get payload, and heterogeneous array new. An array-literal instruction records the static type of one element, which the runtime array object stores.

### Terminators

Each block ends in a `LirTerminator`: return (with or without a value), jump, branch on a condition, or throw.

## Usage

```c
LirProgram lir;
lir_program_init(&lir);

if (!lir_build_program(&lir, &mir_program)) {
    const LirBuildError *error = lir_get_error(&lir);
    // Handle error
}

lir_dump_program(stdout, &lir);
lir_program_free(&lir);
```

`lir_format_error` formats a `LirBuildError` into a caller-supplied buffer, and `lir_dump_program_to_string` returns the dump as a heap-allocated string.

## Design Notes

- LIR is target-independent; the target is chosen in the codegen phase.
- LIR separates logical operations from physical register assignment.
