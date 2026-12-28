# Mid-Level Intermediate Representation (MIR)

## Overview

The MIR is the second intermediate representation. It turns the HIR's expression trees into units made of basic blocks, in which every operation is a single instruction and every jump is explicit.

## Purpose

- Flatten nested expressions into instructions with explicit temporaries
- Turn ternaries and short-circuit operators into basic blocks with branches
- Lower lambdas to separate units plus closure-creation instructions with explicit captures
- Remove code that can never run
- Prepare for low-level code generation

## Key Components

### Files

- **mir.c/h**: MIR program structure, public API, and error formatting
- **mir_instr_types.h**: Locals, values, and instruction types
- **mir_build.c**: `mir_build_program()`, the module initializer unit, and the pruning passes
- **mir_builders.c**: Helpers for appending units, locals, blocks, and instructions
- **mir_value.c**: Value construction, cloning, and destruction
- **mir_cleanup.c**: Destructors for instructions, blocks, and units
- **mir_tco.c**: Self tail-call elimination
- **mir_internal.h**: Internal data structures
- **lower/**: HIR → MIR lowering
  - **mir_lower.c**: Statements, blocks, and parameters
  - **mir_start.c**: The `start` / `boot` unit
  - **mir_lambda.c**: Lambda units, closures, and `|var` non-local-return blocks
  - **mir_assign.c**: Assignment, compound assignment, and increment/decrement
  - **mir_lvalue.c**: Assignable locations: loading and storing through them
  - **mir_store.c**: Store instructions, synthetic locals, and capture cells
  - **mir_control.c**: Ternary and short-circuit lowering
  - **mir_union.c**: Union construction and array literals
  - **mir_manual_cleanup.c**: `cleanup` registrations inside `manual` blocks
  - **expr/**: Expression lowering: calls, members, indexing, templates, string operations, and memory operations
- **capture/**: Closure capture analysis and capture lists
- **dump/**: MIR text dump

## Structure

### Units
A MIR program is a list of units. A unit is one of:
- the **start** unit (`start` or `boot`)
- a **binding** unit for a top-level function
- a **lambda** unit for a nested lambda
- the **init** unit `__mir$module_init`, which runs top-level initializers
- an **asm** unit, which carries raw assembly text and has no blocks

### Basic Blocks
```c
struct MirBasicBlock {
    char           *label;
    MirInstruction *instructions;
    size_t          instruction_count;
    size_t          instruction_capacity;
    MirTerminator   terminator;
};
```

### Terminators
Each basic block ends with a terminator:
- **Return**: Leave the unit, with or without a value
- **Goto**: Unconditional jump
- **Branch**: Conditional jump to one of two blocks
- **Throw**: Stop with an error value

### Instructions
- **Binary and unary operations**, which record the static result type so that the backend can wrap the value to that type's width
- **Calls**
- **Casts**
- **Closure creation**, naming a lambda unit and listing the captured values
- **Member reads and index loads**
- **Stores** to locals, globals, indexed elements, and members
- **Array literals**, which record the element type, and heterogeneous (`arr<?>`) array construction
- **Template literals**
- **Union construction, tag reads, and payload reads**

### Values
MIR values are:
- **Temporaries**: Intermediate computation results
- **Locals**: Parameters, local variables, captures, and synthetic locals
- **Globals**: Top-level bindings and runtime helpers, referred to by name
- **Literals**

## Transformations from HIR

1. **Control flow lowering**: Ternaries and `&&` / `||` become basic blocks with branches.
2. **Expression flattening**: Nested expressions become a sequence of instructions, and each result gets a temporary.
3. **Left-to-right evaluation**: Operands are evaluated left to right. When an operand to the right may write a variable that was read to its left, the earlier value is copied first, so `total + bump()` reads `total` before `bump()` runs.
4. **Closure lowering**: A lambda becomes its own unit and a closure instruction with a capture list. A non-final local that a lambda captures is kept in a heap cell, so writes are visible to both the lambda and the enclosing scope.
5. **Compound assignment and increments**: These become a load, an operation, and a store.
6. **Strings**: `+` on strings becomes a concatenation helper call, and `==` / `!=` on strings become a content comparison helper call.
7. **Memory operations**: These become calls to runtime helpers or, for plain allocation, to the C allocator. `mmio<T>` accesses use dedicated volatile helpers, and `ptr<T, checked>`, `manual checked`, or `--manual-bounds-check` select the bounds-checked helpers.
8. **Non-local return**: A lambda passed to a `|var` parameter is lowered so that its `return` invokes the runtime's non-local-return helpers.
9. **Static arrays**: A `final` top-level array whose elements are all constants (including nested array literals) is emitted as static data and is not built in `__mir$module_init`.

Inline `asm { ... };` statements need no special handling here: HIR has already turned them into calls to hidden asm units.

## Passes

After lowering, `mir_build_program()` runs three passes:

- **Dead module-initializer pruning**: Segments of `__mir$module_init` that have no side effects and whose result no reachable code reads are removed. If nothing remains, `start` no longer calls the initializer.
- **Unreachable unit pruning**: Units that cannot be reached from the entry point are dropped. Asm units are always kept, and a program without a `start` or `boot` unit is not pruned.
- **Self tail-call elimination** (`mir_apply_self_tco`): A call from a unit to itself in tail position is rewritten into a jump back to the start of the unit.

## Data Structures

### MIR Unit
```c
struct MirUnit {
    MirUnitKind    kind;
    char          *name;
    const Symbol  *symbol;
    CheckedType    return_type;
    MirLocal      *locals;
    size_t         parameter_count;
    size_t         next_temp_index;
    MirBasicBlock *blocks;
    // ... counts, asm body, boot and non-local-return flags
};
```

### MIR Instruction
An instruction is a kind plus a kind-specific payload. Instructions that produce a result name the destination temporary:
```c
struct MirInstruction {
    MirInstructionKind kind;
    union {
        struct {
            size_t            dest_temp;
            AstBinaryOperator operator;
            MirValue          left;
            MirValue          right;
            CheckedType       result_type;
        } binary;
        // ... one struct per instruction kind
    } as;
};
```

## Usage

```c
MirProgram mir;
mir_program_init(&mir);

if (!mir_build_program(&mir, &hir_program, false)) {
    const MirBuildError *error = mir_get_error(&mir);
    // Handle error
}

mir_dump_program(stdout, &mir);
mir_program_free(&mir);
```

The third argument of `mir_build_program()` forces bounds-checked helpers for all manual memory operations; the CLI sets it for `--manual-bounds-check`.

## Design Notes

- MIR is the first representation with an explicit control flow graph
- MIR uses a flat array of locals plus numbered temporaries; it is not SSA
- MIR is target-independent; it contains no machine-specific details apart from the text of `asm` units
- No dataflow optimizations (constant propagation, common subexpression elimination) are performed on MIR
