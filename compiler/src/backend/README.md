# Backend (Machine Code Emission)

## Overview

The backend is the final phase of the compiler. It turns the codegen representation into target-specific assembly text.

## Purpose

- Emit native assembly text for x86-64, AArch64 and RISC-V 64
- Handle calling conventions and ABI requirements
- Emit the prologue and epilogue of each function
- Emit calls to runtime helpers with their arguments in the right registers
- Emit the program entry points and static data (string objects, static arrays, type descriptors, `thread_local` initial values)

The backend produces assembly text only. Assembling and linking are done by the CLI's linker driver (`../cli/native_link.c`), which runs the target's `gcc`.

## Key Components

### Machine Code Generation (`machine/`)

- **machine.c/h**: Machine program structure and API
- **machine_build.c**: Builds machine units from LIR and codegen units
- **machine_emit.c**: Emission coordination for a unit's blocks
- **machine_instr.c**: Instruction emission
- **machine_instr_rt.c**, **machine_instr_rt_ext.c**: Runtime helper call emission
- **machine_ops.c**, **machine_ops_unary.c**: Binary, unary and cast operations
- **machine_operand.c**: Operand formatting
- **machine_opcodes.def**: Every instruction the machine layer may produce; an instruction with a mnemonic that is not listed is refused when it is built
- **machine_operands.c**: Reads an instruction's operands into `MachineOperand` values as it is appended. What a bare name means comes from the instruction (a call's operand is a function, a branch's last operand is a block, anything else must be a register of the target), so no back end guesses from spelling
- **machine_operand_preserve.c**: Register preservation around calls, and the entry prologue and return epilogue
- **machine_helpers.c**: Helper functions
- **machine_layout.c**: Frame sizing (helper slots, outgoing stack arguments)
- **machine_internal.h**: Internal data structures
- **machine_dump.c**: Text dump of a machine program

### Assembly Emission (`asm_emit/`)

- **asm_emit.c/h**: Assembly emission API
- **asm_emit_instr.c**: Instruction translation
- **asm_emit_machine_operand.c**: Operand translation for all three targets: one exhaustive switch over `MachineOperandKind`, with the per-target spelling in small functions
- **asm_emit_opcodes.c**: For each target, whether it encodes, expands or must never receive each opcode (exhaustive switches)
- **asm_emit_operand.c**, **asm_emit_operand_ext.c**: Frame layout, operand writing, runtime tag values and float instruction emission
- **asm_emit_entry.c**: Unit prologue and epilogue and program entry glue
- **asm_emit_helpers.c**: Formatting helpers
- **asm_emit_sections.c**: Data emission (static objects, globals, `thread_local` data)
- **asm_emit_symbols.c**: Symbol, label and frame-offset helpers
- **asm_emit_type_desc.c**: Runtime type descriptor emission
- **asm_emit_internal.h**: Internal declarations
- **aarch64/** and **riscv64/**: The AArch64 and RISC-V 64 versions of the entry, helper, instruction and frame-layout modules

### Target Descriptions (`target/`)

- **target.c/h**: Target descriptor API
- **target_x86_64.c**: x86-64 System V
- **target_aarch64.c**: AArch64 AAPCS64
- **target_riscv64.c**: RISC-V 64 LP64D

### Runtime ABI (`runtime_abi/`)

- **runtime_abi.c/h**: Signature of each runtime helper (name, argument roles and registers, return kind)
- **runtime_abi_names.c**: Names of roles and kinds, and the runtime type-tag name for a checked type
- **runtime_abi_dump.c**: Text dump of the helper surface

## Supported Targets

All three targets produce ELF output for Linux. Stack alignment is 16 bytes on each.

### x86-64 (System V ABI)
- Arguments in RDI, RSI, RDX, RCX, R8, R9, then on the stack
- Virtual registers are allocated from R10, R11, R12, R13
- Linked with `gcc -no-pie`

### AArch64 (AAPCS64)
- Arguments in X0-X7
- Virtual registers are allocated from X9-X15
- Linked with `aarch64-linux-gnu-gcc -static`

### RISC-V 64 (LP64D)
- Arguments in A0-A7
- Virtual registers are allocated from T1-T6
- Linked with `riscv64-linux-gnu-gcc -static`

Integer and floating-point code is supported on all three targets.

## Assembly Output Format

The backend generates GNU assembler text. The x86-64 output uses Intel syntax (`.intel_syntax noprefix`):
```asm
.intel_syntax noprefix
.text
.globl calynda_unit_start
calynda_unit_start:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    # ... function body ...
    add rsp, 32
    pop rbp
    ret
```

A hosted program's assembly defines `main`, which calls `calynda_rt_start_process` with the address of `calynda_program_start`. `calynda_program_start` registers static objects and then calls the unit for `start`. Run `calynda asm <file>` to see the output for a program.

## Frame Layout

Stack frame structure (x86-64 example). Each entry is a run of 8-byte words addressed relative to RBP:
```
High addresses
+---------------------------+
| Return address            |
+---------------------------+
| Saved RBP                 | <- RBP
+---------------------------+
| Saved callee-saved regs   |
+---------------------------+
| Frame slots (LIR slots)   |
+---------------------------+
| Spill slots               |
+---------------------------+
| Helper slots              |
+---------------------------+
| Call-preserve slots       |
+---------------------------+
| Outgoing stack arguments  | <- RSP
+---------------------------+
Low addresses
```

Helper slots hold the argument packs passed to runtime helpers (closure captures, call arguments, array elements, template parts). Call-preserve slots hold the allocatable registers that are live across a call.

## Runtime Integration

The backend emits calls to runtime functions for the operations that codegen marked as runtime helpers:
- Closure creation and calls through a callable value
- Array literals, index loads and stores, member loads
- Template literals and casts that involve strings or untyped values
- Unions and `arr<?>`
- `throw`
- Threads, mutexes, futures and atomics
- The type-query builtins

When the compiler passes a value to the runtime it also passes the value's static type as a runtime type tag (`runtime_abi_value_type_name`). The tags are generated from `../surface/types.def`.

## Data Structures

### Machine Program
```c
typedef struct {
    CodegenTargetKind          target;
    const TargetDescriptor    *target_desc;
    MachineUnit               *units;
    size_t                     unit_count;
    MachineThreadLocal        *thread_locals;
    size_t                     thread_local_count;
    MachineStaticArrayObject  *static_array_objects;
    size_t                     static_array_object_count;
    MachineStaticArrayBinding *static_array_bindings;
    size_t                     static_array_binding_count;
    MachineBuildError          error;
    bool                       has_error;
    /* capacity fields omitted */
} MachineProgram;
```

### Machine Unit
```c
struct MachineUnit {
    LirUnitKind       kind;
    char             *name;
    CheckedType       return_type;
    bool              is_exported;
    bool              is_static;
    size_t            parameter_count;
    CheckedType      *parameter_types;
    MachineFrameSlot *frame_slots;
    size_t            frame_slot_count;
    size_t            spill_slot_count;
    size_t            helper_slot_count;
    size_t            outgoing_stack_slot_count;
    MachineBlock     *blocks;
    size_t            block_count;
    char             *asm_body;         /* ASM units only */
    size_t            asm_body_length;
    bool              is_boot;          /* START units only */
};
```

### Machine Instruction
```c
struct MachineInstruction {
    char *text;  // Instruction text
};
```

## Usage

```c
MachineProgram machine;
machine_program_init(&machine);

if (!machine_build_program(&machine, &lir_program, &codegen_program, &hir_program)) {
    const MachineBuildError *error = machine_get_error(&machine);
    // Handle error
}

// Emit assembly for the target recorded in the machine program
if (!asm_emit_program(stdout, &machine)) {
    const char *reason = asm_emit_last_error();  // may be NULL
    // Handle error
}

machine_program_free(&machine);
```

When emission cannot encode an operand or instruction it stops and records the reason; `asm_emit_last_error` returns it. The emitter does not write placeholder output.

## Building Executables

`calynda build` writes the assembly to a temporary file and links it with one `gcc` invocation (the target's linker command), which also assembles it. The steps below show the equivalent by hand for a hosted x86-64 program, run from `compiler/`:
```bash
build/calynda asm program.cal > program.s
gcc -no-pie -pthread -Wl,--gc-sections -s program.s build/calynda_runtime_ms.a -o program
./program
```

- `-s` strips the executable. `calynda build --debug` leaves it out.
- `calynda_runtime_ms.a` is the default (mark-and-sweep) runtime. `--gc legacy` links `calynda_runtime.a`, and `--gc-plugin path.a` links a custom archive.
- A `boot` program is linked with `-nostdlib -static` against `calynda_runtime_boot.a`, without `--gc-sections` and without stripping. Before linking, the CLI checks that the assembly only uses symbols the boot runtime provides and reports each missing language feature by name.
- The cross archives (`calynda_runtime_aarch64.a`, `calynda_runtime_ms_aarch64.a`, `calynda_runtime_boot_aarch64.a`, and the `riscv64` equivalents) are built with `make runtime-aarch64` and `make runtime-riscv64`.

## Design Notes

- The backend is target-specific.
- Assembly emission is text generation; an external assembler and linker (the target's `gcc`) produce the executable.
- The runtime is a separate static archive.
- Assembly emission starts from the reachable roots: machine units, closure wrappers and static arrays that nothing reachable refers to are not emitted.
- Module-scope `final` arrays whose elements are constants are emitted as static objects instead of being built at startup.
- A `thread_local` binding is emitted as an initial image, and each thread's copy is addressed relative to the thread pointer.
- A new target needs a target descriptor and its own set of emission modules, like `asm_emit/aarch64/`.
