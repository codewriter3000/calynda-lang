# Semantic Analysis

## Overview

The semantic analysis phase performs symbol resolution and type checking on the AST. This directory contains the symbol table builder, the type resolver, the type checker, and a text dump of their results.

## Purpose

- Build symbol tables with a scope hierarchy
- Resolve identifiers to their declarations
- Resolve type annotations and check types
- Validate language rules such as modifier combinations, `internal` access, declared array sizes, and where memory operations may appear
- Report errors, warnings, and advisories with source positions

## Key Components

### Symbol Table (`symbol_table/`)

#### Files
- **symbol_table.c/h**: Symbol table API and data structures
- **symbol_table_core.c**: Creation and destruction of scopes, symbols, and overload sets
- **symbol_table_predecl.c**: First pass: declare all top-level bindings and build overload sets
- **symbol_table_analyze.c**: Second pass: walk declarations, lambdas, blocks, and statements
- **symbol_table_analyze_expr.c**: Expression analysis for symbol resolution
- **symbol_table_imports.c**: Import handling for `io.stdlib` and archive dependencies
- **symbol_table_query.c**: Symbol and scope lookup
- **symbol_table_registry.c**: Records of resolutions, unresolved identifiers, and errors
- **symbol_table_internal.h**: Internal helpers

#### Responsibilities
- Create scopes for the program, the `start`/`boot` entry point, lambdas, blocks, and unions
- Register symbols for all declarations
- Resolve identifier expressions to their symbol definitions
- Track unresolved identifiers for error reporting
- Handle import declarations

#### Imports
`io.stdlib` is built into the compiler. Its members (`print` and `input`) are listed in `compiler/src/surface/builtins.def`; there are no library source files behind it. Any other import must name a package exported by an archive dependency, which the CLI passes in through `symbol_table_build_with_archive_deps()`. Importing an unknown module, or an `io.stdlib` member that does not exist, is an error.

### Type Resolution (`type_resolution/`)

#### Files
- **type_resolution.c/h**: Type resolver API
- **type_resolution_expr.c**: Walk expressions to resolve the types written inside them, such as cast targets and lambda parameters
- **type_resolution_resolve.c**: Resolve declared types, including type aliases and array dimensions
- **type_resolution_helpers.c**: Helper functions
- **type_resolution_internal.h**: Internal data structures

#### Responsibilities
- Resolve `AstType` annotations to `ResolvedType` values
- Parse and validate array dimensions, keeping declared extents
- Expand type aliases and reject alias cycles
- Validate layout declarations

### Type Checker (`type_checker/`)

#### Files
- **type_checker.c/h**: Type checker API and infrastructure
- **type_checker_check.c**: `type_checker_check_program()`, type formatting, and sized-array validation
- **type_checker_ops.c**: Operator type checking and assignment targets
- **type_checker_types.c**: Type construction and comparison utilities
- **type_checker_util.c**: Error, warning, and advisory recording; modifier and `internal` access validation
- **type_checker_names.c**: Operator and type name formatting
- **type_checker_internal.h**: Internal helpers
- **expr/**: Expression type checking, including array literals and memory operations
- **block/**: Block and statement type checking
- **lambda/**: Lambda expression type checking
- **convert/**: Building `CheckedType` values from resolved and AST types, assignability, numeric promotion, and integer conversion checks
- **resolve/**: Resolving the type of a symbol or binding, and `start`/`boot` validation

#### Responsibilities
- Infer types for expressions
- Check type compatibility for assignments and operations
- Validate function call arguments and return statements
- Check the built-in functions, built-in types, and memory operations listed in `compiler/src/surface/builtins.def`
- Record non-fatal warnings and opt-in advisories separately from errors

#### Rules enforced here
- Integer widening is implicit. Implicit narrowing is an error and needs an explicit cast such as `int32(value)`. `.length` is `int64`.
- `num` accepts any integer type. Passing a float where `num` is expected is an error.
- An untyped value (a `var` parameter, or an element of `arr<?>`) must be cast before it is used in arithmetic.
- Memory operations (`malloc`, `free`, `deref`, `store`, `offset`, `addr`, `cleanup`, `stackalloc`, `calloc`, `realloc`) are only allowed inside a `manual { ... }` block.
- An explicitly typed, non-`final` binding may omit its initializer. `var` and `final` bindings require one.
- Declared array extents (`int32[2]`) are checked against initializers, assignments, call arguments, parameter defaults, and lambda return values when the size is known.
- A `thread_local` binding must have a number, `bool`, or `char` type and a literal initializer. (`thread_local` in a `boot` program is rejected too, by a later stage of the compiler.)
- `%` is not defined on floats.
- Assigning to a member (`value.count = 5`) is an error; members are read-only. The exception is `.value` on an `mmio<T>`.
- `io.stdlib.print` and `io.stdlib.input` can only be called directly; they cannot be used as values.
- `fence()`, `cacheclean(address)`, and `cachefinal()` are checked for arity and argument kind.

#### Warnings and advisories
The checker keeps warnings and advisories in separate lists from the single hard error. `compiler/WARNINGS_AND_ADVISORIES.md` is the catalog.

- A call through an untyped value warns by default, because it is dispatched by a runtime helper. `--no-performance-warnings` disables this warning.
- A spawned callable that captures a mutable binding produces a data-race warning. `--strict-race-check` turns it into an error.
- Advisories, such as the note about template literals that build strings through runtime helpers, are reported only with `--performance-advisories`.

### Semantic Dumping (`semantic_dump/`)

#### Files
- **semantic_dump.c/h**: Public dump API
- **semantic_dump_scope.c**: Package, import, and scope hierarchy dumping
- **semantic_dump_symbols.c**: Symbol, resolution, and unresolved-identifier dumping
- **semantic_dump_types.c**: Type information dumping
- **semantic_dump_builder.c**: Formatted output building
- **semantic_dump_internal.h**: Internal dump helpers

## Data Structures

### Symbol
```c
struct Symbol {
    SymbolKind      kind;
    char           *name;
    char           *qualified_name;
    const AstType  *declared_type;
    bool            is_inferred_type;
    bool            is_final;
    bool            is_exported;
    bool            is_static;
    bool            is_internal;
    bool            is_thread_local;
    bool            is_untyped;     /* parameter declared with `var` */
    bool            is_block;       /* parameter declared with `|var` */
    bool            is_varargs;     /* parameter declared with `Type...` */
    size_t          generic_param_count;
    AstSourceSpan   declaration_span;
    const void     *declaration;
    Scope          *scope;
    // ... fields for imported and union-variant symbols
};
```

### Scope
```c
struct Scope {
    ScopeKind     kind;
    const void   *owner;
    Scope        *parent;
    Scope       **children;
    Symbol      **symbols;
    OverloadSet **overload_sets;
    // ... counts and capacities
};
```

### CheckedType
```c
typedef struct {
    CheckedTypeKind    kind;
    AstPrimitiveType   primitive;
    size_t             array_depth;
    const ArrayExtent *array_extents;
    const char        *name;              /* for named types and type parameters */
    size_t             generic_arg_count; /* for named types */
    bool               is_bounds_checked; /* for ptr<T, checked> */
} CheckedType;
```

The type checker stores a `TypeCheckInfo` for every expression and symbol. Besides the `CheckedType`, it records whether the value is callable and, if so, its return type and parameter list.

A function value's type is a function type (`CHECKED_TYPE_FUNCTION`), which points at a `CheckedFunctionSignature` owned by the checker: the return type and the parameter types. Two function types are equal when their signatures are, so `tc_checked_type_equals` and `tc_checked_type_assignable` compare them structurally, and `tc_type_check_info_make` marks any value of function type as callable. That is what lets a function read from a variable, an array or another function's result be called.

A binding whose initializer is a lambda is declared with the lambda's return type (`int32 inc = (int32 x) -> x + 1;`); `tc_resolve_binding_symbol` gives the binding the function type. A binding given an existing function may be declared the same way (`int32 held = inc;`) and also gets the function's type; the declared type must equal the function's return type.

Default arguments are filled in only where the call names a function declaration (`tc_callee_names_function_declaration`), because a variable can hold any function of its type. For the same reason `tc_check_function_declaration_not_replaced` rejects assigning to a top-level function, and to a local function declared with defaults. A lambda written where a function type is already known (a call argument, an assigned value, a returned value) is checked against that type's return type by `tc_check_lambda_for_function_type`.

HIR and the stages after it describe a function value the older way, by its return type plus `is_callable` and a signature; `hr_info_type` in `hir_internal.h` makes that conversion at the one place HIR reads the checker's types.

## Multi-Pass Analysis

### Pass 1: Symbol Table Building
1. Process the package declaration and imports
2. Declare all top-level bindings, so that they can refer to each other in any order
3. Walk every declaration body, creating scopes and resolving identifiers

### Pass 2: Type Resolution
1. Resolve all type annotations
2. Record array extents and cast target types

`type_checker_check_program()` runs the type resolver itself, so callers do not invoke it separately.

### Pass 3: Type Checking
1. Type check all expressions
2. Infer types where needed
3. Validate type compatibility and the rules listed above

## Usage

```c
// Build symbol table
SymbolTable symbols;
symbol_table_init(&symbols);
if (!symbol_table_build(&symbols, &program)) {
    const SymbolTableError *error = symbol_table_get_error(&symbols);
    // Handle error
}

// Type check (also runs type resolution)
TypeChecker checker;
type_checker_init(&checker);
if (!type_checker_check_program(&checker, &program, &symbols)) {
    const TypeCheckError *error = type_checker_get_error(&checker);
    // Handle error
}

type_checker_free(&checker);
symbol_table_free(&symbols);
```

`semantic_dump_program(stdout, &symbols, &checker)` writes the scopes, symbols, and types as text.

## Design Notes

- The symbol table is built in two passes to handle forward references
- Type checking happens after full symbol resolution
- A named generic type is carried as a name and an argument count; generic types are not instantiated at this stage
- The checker stops at the first error; warnings and advisories accumulate
- Value types are defined once in `compiler/src/surface/types.def`, and builtin functions, builtin types, memory operations, and `io.stdlib` members once in `compiler/src/surface/builtins.def`. The symbol table and type checker read those tables rather than keeping their own lists.
