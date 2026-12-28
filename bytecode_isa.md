# Bytecode ISA

## Target

The current bytecode backend targets `portable-v1`.

The compiler lowers MIR into a structured bytecode program made of:

- a constant pool,
- bytecode units,
- bytecode basic blocks,
- explicit instructions and terminators.

`calynda bytecode <file.cal>` prints this program as text. That text dump is the only form in which bytecode leaves the compiler: there is no bytecode interpreter or runner and no binary file format. This document describes the in-memory program and the names the dump uses.

## Program Shape

Each `BytecodeProgram` contains:

- a target tag: `portable-v1`
- a constant pool shared across all units
- one bytecode unit for each MIR unit

The constant pool interns four categories:

- literals
- symbols such as globals, member names, and runtime helper names
- template text fragments
- type descriptors for unions and `arr<?>` values

## Units And Blocks

Bytecode units preserve the MIR unit split:

- `start`
- `binding`
- `init`
- `lambda`

MIR also has `asm` units, which hold machine code. Portable bytecode cannot represent them, so `calynda bytecode` rejects a program that contains an `asm` function.

Each unit carries:

- its name
- return type
- locals with kind and type metadata
- parameter count
- temp count
- an ordered list of basic blocks

Each block keeps:

- a label
- a linear instruction sequence
- one explicit terminator

## Values

Bytecode operands are explicit value references:

- temp
- local
- global symbol reference
- constant-pool reference

This keeps the bytecode close to MIR semantics while making all symbolic data interned and backend-owned.

## Instructions

The opcode set mirrors the MIR instruction set:

- `BC_BINARY`
- `BC_UNARY`
- `BC_CLOSURE`
- `BC_CALL`
- `BC_CAST`
- `BC_MEMBER`
- `BC_INDEX_LOAD`
- `BC_ARRAY_LITERAL`
- `BC_TEMPLATE`
- `BC_STORE_LOCAL`
- `BC_STORE_GLOBAL`
- `BC_STORE_INDEX`
- `BC_STORE_MEMBER`
- `BC_UNION_NEW`
- `BC_UNION_GET_TAG`
- `BC_UNION_GET_PAYLOAD`
- `BC_HETERO_ARRAY_NEW`
- `BC_HETERO_ARRAY_GET_TAG`
- `BC_TYPEOF`
- `BC_ISINT`
- `BC_ISFLOAT`
- `BC_ISBOOL`
- `BC_ISSTRING`
- `BC_ISARRAY`
- `BC_ISSAMETYPE`

Terminator opcodes are:

- `BC_RETURN`
- `BC_JUMP`
- `BC_BRANCH`
- `BC_THROW`

## Concurrency Helper Lowering

Portable bytecode has no concurrency-specific opcodes. `spawn`, `Thread.join()`,
`Thread.cancel()`, `Future<T>.get()`, `Future<T>.cancel()`, `Mutex.new()`,
`Mutex.lock()`, `Mutex.unlock()`, and `Atomic<T>.new/load/store/exchange`
lower as `BC_CALL` operations targeting the well-known `__calynda_rt_*`
runtime symbols.

Anything that executed this bytecode would therefore need a runtime that
implements the threading, future, mutex, and atomic helpers.

## Backend Boundary

The backend split is:

- native: AST -> HIR -> MIR -> LIR -> CodegenPlan -> MachineProgram -> x86_64, AArch64, or RISC-V 64 assembly -> linked executable
- bytecode: AST -> HIR -> MIR -> BytecodeProgram portable-v1 -> text dump

The bytecode backend exists so that a future portable execution path can run compiled code. Any future VM work should execute this bytecode or a successor derived from it, not interpret AST, HIR, MIR, or LIR directly.
