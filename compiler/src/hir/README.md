# High-Level Intermediate Representation (HIR)

## Overview

The HIR is the first intermediate representation in the compiler. It lowers the AST into a simpler, more explicit tree in which every expression carries its checked type and every name is resolved to a symbol. Lambdas, ternaries, and nested expressions are still present at this level.

## Purpose

- Attach the type checker's results to the tree
- Replace identifiers with resolved symbol references
- Desugar a number of surface constructs (listed below)
- Prepare for lowering to MIR

## Key Components

### Files

- **hir.c/h**: HIR program structure, `hir_build_program()`, and error reporting
- **hir_types.h**: Statement, block, and top-level declaration types
- **hir_expr_types.h**: Expression node types
- **hir_helpers.c**: List helpers, error recording, and type and layout size helpers
- **hir_memory.c**: Destructors
- **hir_memory_alloc.c**: Node allocation
- **hir_internal.h**: The build context shared by the lowering code
- **lower/**: AST → HIR lowering
  - **hir_lower.c**: Parameters, callable signatures, lambda bodies, and blocks
  - **hir_lower_decls.c**, **hir_lower_decls_bind.c**: Top-level declarations
  - **hir_lower_expr.c**, **hir_lower_expr_ext.c**: Expressions, builtin calls, templates, and call arguments
  - **hir_lower_expr_memory.c**: Memory operations and `mmio<T>.value`
  - **hir_lower_stmt.c**: Statements, swap, and inline assembly
- **dump/**: HIR text dump (`hir_dump_program()`, `hir_dump_program_to_string()`)

## Transformations

### From AST to HIR

1. **Explicit typing**: Every expression is annotated with its `CheckedType`, and callable values carry a callable signature.
2. **Name resolution**: Identifiers become symbol references.
3. **Desugaring**:
   - Grouping parentheses are removed.
   - An expression-bodied lambda gets a block body.
   - A typed binding without an initializer gets a concrete default (`0`, `0.0`, `false`, or `null`), so later stages never see an empty initializer.
   - An `exit;` statement becomes a `return` without a value.
   - A swap statement (`a >< b;`) becomes a temporary binding and two assignments.
   - An `asm { ... };` statement becomes a hidden zero-argument asm unit plus an ordinary call to it.
   - Omitted arguments are filled from parameter defaults, and the arguments for a variadic parameter are packed into one array.
   - `spawn`, the `Thread` / `Mutex` / `Future` / `Atomic` members, the type queries (`typeof`, `isint`, ...), `car` / `cdr`, `fence()`, `cacheclean()`, and `cachefinal()` become calls to runtime helpers. The type queries also pass the static type of their argument.
   - A template literal with no interpolation becomes a string literal. A template that is a single `${value}` becomes a cast to `string` (or the value itself when it is already a string), except in `boot` programs, inside `manual` blocks, or under `--size-focus`, where it stays a template.
4. **Memory operations**: Each memory operation records the element type and size of the pointer it works on, whether the pointer is `ptr<T, checked>`, and whether it is an `mmio<T>` whose accesses must stay volatile.

Compound assignments, increments and decrements, ternaries, and other templates are kept as they are and lowered later, in MIR.

## Data Structures

### HIR Program
```c
typedef struct {
    bool              has_package;
    HirNamedSymbol    package;
    HirNamedSymbol   *imports;
    size_t            import_count;
    HirTopLevelDecl **top_level_decls;
    size_t            top_level_count;
    HirBuildError     error;
    bool              has_error;
    // ... capacities
} HirProgram;
```

### Top-Level Declarations
A top-level declaration is one of:
- a **binding** (`HirBindingDecl`), with its type, modifiers, callable signature, and initializer. A function is a binding whose initializer is a lambda.
- the **start** declaration (`HirStartDecl`), with an `is_boot` flag
- a **union** declaration (`HirUnionDecl`)
- an **asm** declaration (`HirAsmDecl`), whose body is raw assembly text

### HIR Expressions
HIR expressions are similar to AST expressions, with these differences:
- All names are resolved to symbols
- All have explicit type information
- There are no grouping or spawn nodes

### HIR Statements
- Local bindings, always with an initializer
- Return and throw statements
- Expression statements
- Manual blocks, with a `checked` flag

## What HIR is NOT

- HIR is **not** in SSA form (Static Single Assignment)
- HIR does **not** have basic blocks; branching is still expressed with ternary expressions and lambdas
- HIR does **not** analyze closure captures; that happens during MIR lowering

## Usage

```c
HirProgram hir;
hir_program_init(&hir);

if (!hir_build_program(&hir, &ast_program, &symbols, &checker)) {
    const HirBuildError *error = hir_get_error(&hir);
    // Handle error
}

hir_program_free(&hir);
```

`hir_build_program()` requires a type checker that has already checked the program without error.

## Design Notes

- HIR maintains a close correspondence to the original source
- HIR is easier to analyze than the AST because types are explicit and names are resolved
- HIR is the last representation in which lambdas are still expressions
