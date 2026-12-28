# Bytecode

## Overview

The bytecode module lowers a MIR program into a `BytecodeProgram` for the `portable-v1` target and prints it as text. `calynda bytecode <file.cal>` runs the compiler as far as MIR, lowers it here, and writes the dump to standard output.

The dump is the only output. There is no bytecode interpreter or runner, no binary file format, and no way to save or load a bytecode program. The instruction set is described in [bytecode_isa.md](../../../bytecode_isa.md).

## What It Is For

- Inspecting a program in a target-independent form that is close to MIR, with symbols, literals and template text interned in one constant pool.
- Regression tests: the `test_bytecode_dump*` unit tests compare dumps with expected text.
- A starting point for a portable execution format, should one be built later.

## Layout

The directory holds the program model, the lowering from MIR, and a `dump/` subdirectory.

- **`bytecode.h`, `bytecode_instr_types.h`**: The public data model (`BytecodeProgram`, `BytecodeUnit`, `BytecodeBasicBlock`, `BytecodeInstruction`, `BytecodeValue`, `BytecodeConstant`) and the public functions.
- **`bytecode.c`**: Program initialisation and release, error access and formatting, and `bytecode_build_program`.
- **`bytecode_lower.c`, `bytecode_lower_instr.c`**: Lowering of MIR units, blocks, instructions and terminators.
- **`bytecode_constants.c`**: Interning of literal, symbol and text constants, and conversion of MIR values and template parts.
- **`bytecode_helpers.c`, `bytecode_memory.c`**: Error reporting, unit lookup, type-descriptor constants, union and `arr<?>` construction, and release of instructions, blocks and units.
- **`bytecode_internal.h`**: Declarations shared by the files above.
- **`dump/`**: The text dump (`bytecode_dump_program`, `bytecode_dump_program_to_string`) and the name tables it uses.

## Program Shape

A `BytecodeProgram` has a target (`portable-v1`), a constant pool, and one unit for each MIR unit.

The constant pool holds four kinds of constant: literals, symbols (globals, member names, runtime helper names), template text, and type descriptors for unions and `arr<?>` values.

A unit has a kind (`start`, `binding`, `init` or `lambda`), a name, a return type, its locals (parameters, locals, captures and synthetic locals), a parameter count, a temp count, and a list of basic blocks. A block has a label, a sequence of instructions, and one terminator.

The bytecode is register-style, not stack-based. An operand is a temp, a local, a global, or a constant-pool reference, and an instruction names the temp it writes.

## Lowering

`bytecode_build_program` walks the MIR program and translates each unit, block, instruction and terminator one for one. It does not optimise. Dead-code removal and tail-call rewriting have already happened in MIR.

Calls to runtime helpers stay as `BC_CALL` instructions whose callee is a symbol constant such as `__calynda_rt_stdlib_print1`. Threads, futures, mutexes and atomics are lowered the same way; there are no opcodes specific to them.

A program that contains an `asm` function is rejected, because portable bytecode cannot carry machine code:

```text
bytecode error: Portable bytecode cannot represent the inline assembly function 'f'. Use 'calynda asm' or 'calynda build' for programs that contain asm functions.
```

## The Dump

For this program:

```cal
import io.stdlib;

start(string[] args) -> {
    stdlib.print("hi");
    return 0;
};
```

`calynda bytecode` prints a header line, the constant pool, and then each unit with its locals and blocks:

```text
BytecodeProgram target=portable-v1 constants=3 units=1
  Constants:
    c0 symbol "__calynda_rt_stdlib_print1"
    c1 literal kind=string text="hi"
    c2 literal kind=integer text="0"
  Unit name=start kind=start return=int32 params=1 locals=1 temps=1 blocks=1
    Locals:
      Local index=0 kind=parameter name=args type=string[] final=false
    Blocks:
      Block bb0:
        BC_CALL t0 <- global(c0:"__calynda_rt_stdlib_print1")(const(c1:string("hi")))
        BC_RETURN const(c2:integer("0"))
```

A bytecode program's types point into the type checker's storage, so the checker must outlive the program: dump or use it before `type_checker_free`.

## Usage

```c
BytecodeProgram bytecode;
bytecode_program_init(&bytecode);

if (!bytecode_build_program(&bytecode, &mir_program)) {
    char message[512];
    bytecode_format_error(bytecode_get_error(&bytecode), message, sizeof(message));
    /* report message */
}

bytecode_dump_program(stdout, &bytecode);

bytecode_program_free(&bytecode);
```

`bytecode_dump_program_to_string` returns the same text as a heap-allocated string that the caller frees.
