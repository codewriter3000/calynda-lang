# Runtime Library Interface

## Overview

The runtime module is the library that compiled Calynda programs link against, and the interface between that library and the compiler. It defines data layouts, ABI conventions and helper function signatures, and implements the helpers.

## Purpose

- Define runtime data structures and their binary layout
- Specify runtime function signatures (ABI)
- Document memory management conventions
- Enable compiler to generate correct runtime calls
- Support runtime introspection and debugging

## Key Components

### Files

- **runtime.h**: Runtime API and data structures
- **runtime_internal.h**: Internal declarations shared by the runtime modules
- **runtime_gc.h**: The five-function interface every GC backend implements
- **runtime.c**: Object checks, string creation, static-object registration, fatal-error handling, and the type queries (`typeof`, `isint`, and the others)
- **runtime_manual.c**: Manual-memory helpers (`deref`, `store`, `offset`, `addr`, `stackalloc`, and the `mmio<T>` loads and stores)
- **runtime_boot.c**: The freestanding runtime for `boot` programs
- **alloc/**: The GC backends: `runtime_alloc_ms.c` (mark-and-sweep, the default) and `runtime_alloc_legacy.c` (append-only registry)
- **ops/**: `runtime_ops.c` holds closures, calls, `print` and `input`, arrays, casts, `throw` and process start; `runtime_nlr.c` holds the non-local-return slots used by `|var` parameters
- **format/**: `runtime_format.c` (value formatting and template building), `runtime_names.c` (object-kind and type-tag names, layout dump), `runtime_bounds.c` (bounds-checked memory helpers for `manual checked`)
- **objects/**: `runtime_threads.c` (threads, mutexes, futures, atomics) and `runtime_union.c` (unions and `arr<?>`)

### Archives

The build produces three static archives per target:

- `calynda_runtime_ms.a`: the hosted runtime with the mark-and-sweep GC. This is the default.
- `calynda_runtime.a`: the hosted runtime with the legacy append-only registry, selected with `--gc legacy`.
- `calynda_runtime_boot.a`: the freestanding runtime, linked into `boot` programs.

The AArch64 and RISC-V 64 archives carry a `_aarch64` or `_riscv64` suffix (for example `calynda_runtime_ms_aarch64.a`) and are built with `make runtime-aarch64` and `make runtime-riscv64`. `--gc-plugin path.a` links a custom archive in place of the hosted one.

The runtime is compiled with `-Os`, one function per section, and programs are linked with `--gc-sections`, so an executable contains only the helpers it reaches. The boot runtime is additionally compiled with `-ffreestanding -fno-builtin -fno-stack-protector -fno-tree-loop-distribute-patterns` (the last keeps the compiler from turning a byte loop into a call to `memset`) and does not depend on libc or pthreads.

## Runtime Data Types

### Value Representation
Calynda uses a 64-bit word for all values:
```c
typedef uint64_t CalyndaRtWord;
```

- A word whose static type is a scalar (an integer, a float, `bool` or `char`) holds that value directly.
- A word whose static type is an object type (`string`, an array, a closure, a union) holds a pointer to the object.
- A word whose static type is `external` (a `var` parameter, an element read from `arr<?>`, the result of a call through an untyped value) is null, a pointer to an object, or a pointer to a `CalyndaRtBox` that records the scalar's type tag and payload. An untyped value therefore always carries its run-time type.

The type tags (`CalyndaRtTypeTag`) and their names are generated from `../surface/types.def`, so the compiler and the runtime share one definition. When the compiler passes a value to a helper that formats, casts or prints it, it also passes the value's static type tag.

### Object Layout
All heap objects start with a header:
```c
typedef struct {
    uint32_t  magic;    // 0x434C5944 ("CLYD")
    uint32_t  kind;     // Object type discriminator
    uintptr_t gc_word;  // Reserved for the GC backend (for example a mark bit)
} CalyndaRtObjectHeader;
```

### String Objects
```c
typedef struct {
    CalyndaRtObjectHeader header;
    size_t                length;
    char                 *bytes;
} CalyndaRtString;
```

### Array Objects
```c
typedef struct {
    CalyndaRtObjectHeader header;
    size_t                count;
    CalyndaRtWord        *elements;
    uint64_t              element_tag;  // CalyndaRtTypeTag of every element
} CalyndaRtArray;
```

The element tag lets an array format its own contents (`[1, 2, 3]`) and report its type.

### Closure Objects
```c
typedef struct {
    CalyndaRtObjectHeader header;
    CalyndaRtClosureEntry entry;          // Function pointer (see Calling Convention)
    size_t                capture_count;
    CalyndaRtWord        *captures;
} CalyndaRtClosure;
```

### Union Objects
```c
typedef struct {
    CalyndaRtObjectHeader        header;
    const CalyndaRtTypeDescriptor *type_desc;
    uint32_t                      tag;      // Variant index
    CalyndaRtWord                 payload;
} CalyndaRtUnion;
```

### Heterogeneous Arrays (`arr<?>`)
```c
typedef struct {
    CalyndaRtObjectHeader          header;
    const CalyndaRtTypeDescriptor *type_desc;
    size_t                         count;
    CalyndaRtWord                 *elements;
} CalyndaRtHeteroArray;
```

`runtime.h` also defines the thread, mutex, future, atomic and box objects.

## Runtime Functions

### Memory Management

Managed objects are allocated through the GC backend interface in `runtime_gc.h`:
```c
void  rt_gc_init(void);                        // Once, before any managed allocation
void *rt_alloc_managed(size_t size);           // Zeroed, GC-tracked; never returns NULL
void  rt_register_static_managed(void *ptr);   // Register a static object as a root
void  rt_gc_hint(void);                        // After each allocation; may collect
void  rt_gc_shutdown(void);                    // At process exit
```

A custom archive passed with `--gc-plugin` must export these five symbols.

### String Operations
```c
// Create string from C string
CalyndaRtWord calynda_rt_make_string_copy(const char *bytes);

// Get C string from Calynda string
const char *calynda_rt_string_bytes(CalyndaRtWord word);
```

### Closure Operations
```c
// Create closure with captures
CalyndaRtWord __calynda_rt_closure_new(
    CalyndaRtClosureEntry code_ptr,
    size_t capture_count,
    const CalyndaRtWord *captures
);

// Call closure or function
CalyndaRtWord __calynda_rt_call_callable(
    CalyndaRtWord callable,
    size_t argument_count,
    const CalyndaRtWord *arguments
);
```

### Array Operations
```c
// Create array from elements; the third argument is the element type tag
CalyndaRtWord __calynda_rt_array_literal(
    size_t element_count,
    const CalyndaRtWord *elements,
    CalyndaRtWord element_type_tag
);

// Get array length
size_t calynda_rt_array_length(CalyndaRtWord word);

// Index load/store
CalyndaRtWord __calynda_rt_index_load(CalyndaRtWord target, CalyndaRtWord index);
void __calynda_rt_store_index(CalyndaRtWord target, CalyndaRtWord index, CalyndaRtWord value);
```

### Union Operations
```c
// Create union variant
CalyndaRtWord __calynda_rt_union_new(
    const CalyndaRtTypeDescriptor *type_desc,
    uint32_t variant_tag,
    CalyndaRtWord payload
);

// Get variant tag
uint32_t __calynda_rt_union_get_tag(CalyndaRtWord value);

// Extract payload
CalyndaRtWord __calynda_rt_union_get_payload(CalyndaRtWord value);
```

### Type Conversions
```c
// Cast between types at run time
CalyndaRtWord __calynda_rt_cast_value(
    CalyndaRtWord source,
    CalyndaRtTypeTag target_type_tag,
    CalyndaRtTypeTag source_type_tag
);
```

### Template Literals
```c
// Build template string from parts
CalyndaRtWord __calynda_rt_template_build(
    size_t part_count,
    const CalyndaRtTemplatePart *parts
);
```

### Errors
```c
// Print "Unhandled throw: <value>" to stderr and stop the program
void __calynda_rt_throw(CalyndaRtWord value) __attribute__((noreturn));

// Called by generated code when an integer divisor is zero
void __calynda_rt_division_by_zero(void) __attribute__((noreturn));
```

A `throw`, an integer division or modulo by zero (`runtime: division by zero`), and the other runtime errors stop the program with exit status 70 (`CALYNDA_RT_EXIT_RUNTIME_ERROR`). Running out of memory exits with 71 (`CALYNDA_RT_EXIT_RUNTIME_OOM`).

### Strings and `io.stdlib`
```c
// 1 when both strings have the same contents (or both are null), else 0
CalyndaRtWord __calynda_rt_string_equals(CalyndaRtWord left, CalyndaRtWord right);

// io.stdlib.print(value) and io.stdlib.input() / io.stdlib.input(prompt)
CalyndaRtWord __calynda_rt_stdlib_print1(CalyndaRtWord value);
CalyndaRtWord __calynda_rt_stdlib_input0(void);
CalyndaRtWord __calynda_rt_stdlib_input1(CalyndaRtWord prompt);
```

`io.stdlib` is built into the compiler and has exactly two members, `print` and `input`. The compiler lowers calls to them to the helpers above. There is no library of `.cal` modules.

### Other Helper Families

`runtime.h` also declares the helpers for threads, mutexes, futures and atomics, the type queries, `car` / `cdr`, the manual-memory operations and their bounds-checked versions, the `mmio<T>` loads and stores, `fence` / `cacheclean` / `cachefinal`, and the non-local-return slots (`__calynda_rt_nlr_push`, `_invoke`, `_check_pop`, `_get_value`) that implement `|var` parameters. The slot stack is per thread.

## Program Entry

### Start Function
```c
typedef CalyndaRtWord (*CalyndaRtProgramStartEntry)(CalyndaRtWord arguments);

int calynda_rt_start_process(
    CalyndaRtProgramStartEntry entry,
    int argc,
    char **argv
);
```

The generated `main` calls `calynda_rt_start_process` with the program's entry. The runtime initializes the GC, builds the `string[]` of arguments from `argv[1..]`, invokes the entry, and returns the process exit status.

## Calling Convention

### Direct Calls
- A call to a known function passes each argument as one `CalyndaRtWord` in the target's argument registers and returns one `CalyndaRtWord`.

### Calls Through a Value
- The runtime calls a closure through its entry point:
  ```c
  typedef CalyndaRtWord (*CalyndaRtClosureEntry)(const CalyndaRtWord *captures,
                                                 size_t capture_count,
                                                 const CalyndaRtWord *arguments,
                                                 size_t argument_count);
  ```
- The compiler emits a wrapper (`calynda_closure_<unit>`) for each function that is used as a value. The wrapper loads the captures pointer into the target's closure-environment register, unpacks the argument array into argument registers, and calls the unit.
- Each closure entry is preceded in the code section by its signature (parameter count, parameter type tags, return type tag). `__calynda_rt_call_dynamic`, which handles calls through an untyped value, reads it to convert arguments and the result, and reports a call with the wrong number of arguments as a runtime error.

## Memory Model

- Hosted programs use a garbage collector. The default is mark-and-sweep (`calynda_runtime_ms.a`); `--gc legacy` selects the append-only registry (`calynda_runtime.a`), and `--gc-plugin path.a` links a custom backend.
- Manual memory (`manual`, `manual checked`, `ptr<T>`, `stackalloc`, `cleanup`) is separate from the GC-managed object model. Its helpers are in `runtime_manual.c` and `format/runtime_bounds.c`.
- The boot runtime has no GC. Its heap is a fixed region inside the image (64 KiB; `make BOOT_HEAP_CAPACITY=<bytes>` changes it) managed as a list of blocks: first fit, split on allocation, joined with the next free block on release. String and array objects come from it and are never freed; `malloc`, `calloc`, `realloc`, `free` and `stackalloc` in `manual` blocks use the same heap, and the four C names are weak symbols so an image can bring its own allocator.

## Boot Runtime

`runtime_boot.c` implements only part of the language: string equality, typed arrays (literal, index load and store, `car` / `cdr`, `.length`), integer division-by-zero trapping, `mmio<T>` loads and stores, manual memory (the heap operations, `stackalloc`, `ptr<T>` access and the checked forms, which trap on a bad access or a full heap), and `fence` / `cacheclean` / `cachefinal`. `calynda build` and `calynda check` report by name each language feature a `boot` program uses that this runtime does not provide. `make test` checks that the list of boot exports in `../cli/native_link.c` matches the built archive.

## Debugging Support

### Runtime Introspection
```c
// Check if word is object pointer
bool calynda_rt_is_object(CalyndaRtWord word);

// Get object header
const CalyndaRtObjectHeader *calynda_rt_as_object(CalyndaRtWord word);

// Format value as string
bool calynda_rt_format_word(CalyndaRtWord word, char *buffer, size_t buffer_size);
```

### Layout Dumping
```c
// Dump runtime data structure layouts
bool calynda_rt_dump_layout(FILE *out);
```

## Platform-Specific Details

### x86-64 System V ABI
- `CalyndaRtWord` passed in RDI, RSI, RDX, RCX, R8, R9, then on the stack
- Return in RAX
- Closure environment register: R15

### AArch64
- `CalyndaRtWord` passed in X0-X7
- Return in X0
- Closure environment register: X28

### RISC-V 64
- `CalyndaRtWord` passed in A0-A7
- Return in A0
- Closure environment register: S11

## Design Notes

- The runtime is written in C.
- The runtime ABI is not stable between compiler versions. Compiled programs must be linked against the runtime archives built from the same source as the compiler.
- The runtime is linked as a static archive.
- Runtime symbols are prefixed with `calynda_rt_`, `__calynda_rt_` or `__calynda_`. The compiler-emitted helper calls use the two underscore-prefixed forms.
