# Code Generation

## Overview

The codegen phase prepares a LIR program for one target. For every LIR instruction it records whether the backend can emit it directly or must call a runtime helper, and it assigns each virtual register to a physical register or a spill slot. It does not emit machine instructions; that happens in the backend.

## Purpose

- Classify each LIR instruction and terminator as a direct pattern or a runtime-helper call
- Assign virtual registers to physical registers or spill slots
- Map LIR slots to frame slots
- Infer the checked type of each virtual register
- Carry `asm` unit bodies and the `boot` flag through to the backend

## Key Components

### Files

- **codegen.c/h**: Codegen program structure and public API
- **codegen_build.c**: Builds one codegen unit from one LIR unit (frame slots, register assignment, blocks)
- **codegen_helpers.c**: Error reporting, free functions, and the selection of a direct pattern or runtime helper for each instruction and terminator
- **codegen_infer.c**: Virtual-register type inference
- **codegen_internal.h**: Internal build context and helper declarations
- **codegen_dump.c**, **codegen_dump_helpers.c**: Text dump of a codegen program
- **codegen_names.c**: Names of targets, registers, direct patterns and runtime helpers

## Key Concepts

### Instruction Selection

Each LIR instruction is mapped to one of two selections:

1. **Direct patterns** (`CodegenDirectPattern`), which the backend emits as native instructions:
   - incoming argument moves, capture loads and outgoing arguments
   - scalar binary and unary operations
   - casts where both types are scalar and neither is `string`
   - calls to a global
   - stores to a slot or a global
   - return, jump and branch terminators

2. **Runtime helpers** (`CodegenRuntimeHelper`), which the backend emits as calls into the runtime:
   - closure creation
   - calls through a callable value
   - member loads and index loads, and stores to an index or a member
   - array literals and template literals
   - casts that involve a non-scalar type or `string`
   - union construction, tag and payload access, and `arr<?>` construction
   - `throw`
   - calls to the type-query builtins (`typeof`, `isint`, `isfloat`, `isbool`, `isstring`, `isarray`, `issametype`)

The `CodegenRuntimeHelper` enum also names the thread, mutex, future and atomic helpers.

### Register Assignment

Each virtual register gets one location:

```c
typedef struct {
    size_t              vreg_index;
    CheckedType         type;
    CodegenVRegLocation location;  /* register or spill slot */
} CodegenVRegAllocation;
```

The assignment is by index. Virtual register `i` gets the target's `i`-th allocatable register; once the allocatable registers are used up, every further virtual register gets its own spill slot. There is no liveness analysis and registers are not reused within a unit.

### Frame Slots

Every LIR slot becomes one `CodegenFrameSlot` with the same index, kind, name, type and `final` flag. The byte layout of the stack frame is computed by the backend.

## Data Structures

### Codegen Program

```c
typedef struct {
    CodegenTargetKind        target;
    const TargetDescriptor  *target_desc;
    CodegenUnit             *units;
    size_t                   unit_count;
    CodegenBuildError        error;
    bool                     has_error;
} CodegenProgram;
```

### Codegen Unit

```c
struct CodegenUnit {
    LirUnitKind            kind;
    char                  *name;
    const Symbol          *symbol;
    CheckedType            return_type;
    CodegenFrameSlot      *frame_slots;
    size_t                 frame_slot_count;
    CodegenVRegAllocation *vreg_allocations;
    size_t                 vreg_count;
    size_t                 spill_slot_count;
    CodegenBlock          *blocks;
    size_t                 block_count;
    char                  *asm_body;         /* ASM units only */
    size_t                 asm_body_length;
    bool                   is_boot;          /* START units only */
};
```

### Selected Instructions

```c
typedef struct {
    LirInstructionKind kind;
    CodegenSelection   selection;  /* direct pattern or runtime helper */
} CodegenSelectedInstruction;
```

## Target Abstraction

The codegen phase takes a `TargetDescriptor` (see `../backend/target/`) and reads the target's allocatable registers from it. The descriptor also carries the argument registers, callee-saved registers, word size and stack alignment that the backend uses.

## Usage

```c
const TargetDescriptor *target = target_get_default();
/* or target_get_descriptor(TARGET_KIND_AARCH64_AAPCS_ELF), etc. */

CodegenProgram codegen;
codegen_program_init(&codegen);

if (!codegen_build_program(&codegen, &lir_program, target)) {
    const CodegenBuildError *error = codegen_get_error(&codegen);
    // Handle error
}

codegen_dump_program(stdout, &codegen);
codegen_program_free(&codegen);
```

## Design Notes

- Codegen is target-aware but does not produce machine instructions.
- Machine code emission happens in the backend.
