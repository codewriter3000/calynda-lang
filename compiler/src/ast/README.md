# Abstract Syntax Tree (AST)

## Overview

The AST module defines the data structures that represent the syntactic structure of a Calynda program. The parser builds the tree, and every later compiler phase reads it.

## Purpose

- Define the AST node types for the Calynda language
- Provide constructors and destructors for AST nodes
- Own the memory of the tree
- Preserve source location information for error reporting

## Key Components

### Files

- **ast.c/h**: Core AST API: types, qualified names, parameter lists, primitive-type queries, and the program node
- **ast_types.h**: Modifiers, primitive types, type annotations, parameters, literals, and operator enums
- **ast_decl_types.h**: Expression, statement, and top-level declaration node types
- **ast_expressions.c**: Blocks, expression lists, literals, and expression nodes
- **ast_statements.c**: Statements, parameter lists, and top-level declarations with their modifiers
- **ast_declarations.c**: The program node, imports, and union declarations
- **ast_internal.h**: Helpers shared between the AST source files
- **dump/**: AST text dump used by tests and debugging
  - **ast_dump.c/h**: Public dump API
  - **ast_dump_expr.c**: Expression dumping
  - **ast_dump_stmt.c**: Statement dumping
  - **ast_dump_decl.c**: Declaration dumping
  - **ast_dump_types.c**: Type annotation dumping
  - **ast_dump_names.c**: Modifier, type, and operator names
  - **ast_dump_internal.h**: Internal dump helpers

The primitive type list (`AstPrimitiveType`) is generated from `compiler/src/surface/types.def`, and the memory operation list (`AstMemoryOpKind`) is generated from `compiler/src/surface/builtins.def`. Alias spellings such as `int` or `double` are not separate types: the parser replaces them with the type they name.

## Node Categories

### Program
- **Package declaration**: the optional qualified package name
- **Import declarations**: plain, alias, wildcard, and selective imports
- **Top-level declarations**: see below

### Top-Level Declarations
- **Start declaration**: the `start` or `boot` entry point
- **Binding declarations**: top-level bindings with their modifiers. A function is a binding whose initializer is a lambda.
- **Union declarations**: tagged unions with generic parameters and variants
- **Type alias declarations**
- **Layout declarations**: named field layouts
- **Assembly declarations**: `asm` functions, whose body is kept as raw text

### Statements
- **Local bindings**
- **Return, exit, and throw statements**
- **Expression statements**
- **Manual blocks** (`manual { ... }`, optionally `checked`)
- **Swap statements** (`a >< b;`)
- **Inline assembly statements** (`asm { ... };`), whose body is kept as raw text

### Expressions
- **Literals**: integers, floats, strings, characters, booleans, `null`, and template literals with their text and expression parts
- **Identifiers**
- **Lambda expressions**
- **Assignment, ternary, binary, and unary operations**
- **Function calls**
- **Member access and indexing**
- **Casts to a primitive type**
- **Array literals**
- **Grouping and the discard expression (`_`)**
- **Post-increment and post-decrement**
- **Memory operations** (`malloc`, `store`, and the other operations listed in `builtins.def`)
- **Spawn expressions**
- **Non-local return expressions** (`return expr` passed to a `|var` parameter)

### Types
- **Void**
- **Primitive types**: `int32`, `float64`, `bool`, `char`, `string`, and the others in `types.def`
- **Array dimensions**: `T[]` and `T[N]`. Each dimension records whether an extent was written and keeps the extent literal, so that semantic analysis can check declared sizes.
- **`arr<...>` and `ptr<...>`**: built-in generic forms. `arr<?>` is recorded with a wildcard generic argument.
- **Named types**: user-defined types with optional generic arguments. `mmio<T>` and `num` are parsed as named types.
- **`Thread`, `Mutex`, `Future`, and `Atomic`**: built-in concurrency types

### Parameters

A parameter records its type, name, optional default expression, and three flags: `is_varargs` for `Type... name`, `is_untyped` for a parameter declared with `var`, and `is_block` for a `|var` early-return parameter.

### Bindings without an initializer

Top-level and local bindings may omit their initializer (`Type name;`). The AST stores a null initializer in that case and does not invent a value. The rule that `var` and `final` bindings still need an initializer is enforced by semantic analysis.

## Data Structure Highlights

### Source Locations
Expressions and statements carry a source span, and named declarations carry the span of their name:
```c
typedef struct {
    int start_line;
    int start_column;
    int end_line;
    int end_column;
} AstSourceSpan;
```

### Expressions
```c
struct AstExpression {
    AstExpressionKind kind;
    AstSourceSpan     source_span;
    union {
        AstLiteral          literal;
        char               *identifier;
        AstBinaryExpression binary;
        AstCallExpression   call;
        // ... more variants
    } as;
};
```

## Memory Management

All AST nodes are allocated on the heap and must be explicitly freed using the provided `*_free()` functions. The AST owns all child nodes and frees them recursively. `ast_program_free()` releases a whole program.

## Debugging Support

The dump functions in `dump/ast_dump.h` write a readable form of the tree:
```c
ast_dump_program(stdout, &program);
```

`ast_dump_program_to_string()` and `ast_dump_expression_to_string()` return the same text as a heap-allocated string.

## Design Notes

- All strings are dynamically allocated and owned by the AST
- Comments are discarded by the tokenizer and do not appear in the AST
- Generic type arguments are represented as lists
