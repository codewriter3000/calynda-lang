# Tokenizer

## Overview

The tokenizer (lexical analyzer) is the first phase of the compiler. It converts raw source code text into a stream of tokens that can be consumed by the parser.

## Purpose

- Break down source code into meaningful lexical units (tokens)
- Handle all Calynda language syntax including keywords, operators, literals, and punctuation
- Support template literals with interpolation
- Track source location (line and column) for error reporting
- Handle special constructs like inline assembly blocks

## Key Components

### Files

- **tokenizer.c/h**: Main tokenizer implementation and public API
- **tokenizer_keywords.c**: Identifier scanning and keyword recognition
- **tokenizer_literals.c**: Parsing of numeric, string, character, and template literals
- **tokenizer_punctuation.c**: Recognition of operators and punctuation symbols
- **tokenizer_type_names.c**: `token_type_name()`, the printable name of each token type
- **tokenizer_internal.h**: Internal helper functions and state management

The keyword table is not written by hand. Reserved words come from `compiler/src/surface/keywords.def`, primitive type names and their alias spellings from `compiler/src/surface/types.def`, and the memory operation names from `compiler/src/surface/builtins.def`. Adding a word to one of those files adds it to the tokenizer.

### Token Types

The tokenizer recognizes several categories of tokens:

- **Literals**: `TOK_INT_LIT`, `TOK_FLOAT_LIT`, `TOK_CHAR_LIT`, `TOK_STRING_LIT`
- **Template Literals**: `TOK_TEMPLATE_START`, `TOK_TEMPLATE_MIDDLE`, `TOK_TEMPLATE_END`, `TOK_TEMPLATE_FULL`
- **Identifiers**: `TOK_IDENTIFIER`
- **Keywords**: `TOK_PACKAGE`, `TOK_IMPORT`, `TOK_VAR`, `TOK_RETURN`, `TOK_THREAD_LOCAL`, `TOK_MMIO`, etc.
- **Memory operations**: `TOK_MALLOC`, `TOK_FREE`, `TOK_STORE`, etc. (see below)
- **Primitive Types**: `TOK_INT8`, `TOK_INT32`, `TOK_FLOAT64`, `TOK_BOOL`, etc., and the alias spellings `TOK_INT`, `TOK_LONG`, `TOK_DOUBLE`, etc.
- **Operators**: `TOK_PLUS`, `TOK_ASSIGN`, `TOK_EQ`, `TOK_LOGIC_AND`, etc.
- **Punctuation**: `TOK_LPAREN`, `TOK_SEMICOLON`, `TOK_DOT`, etc.
- **Special**: `TOK_EOF`, `TOK_ERROR`, and `TOK_ASM_BODY`

`num` is not a keyword. It reaches the parser as an ordinary identifier.

### Special Features

#### Template Literal Support
The tokenizer maintains a stack to track nested template literal interpolations (e.g., `` `Hello ${name}` ``), supporting up to 32 levels of nesting.

#### Inline Assembly
After the `asm` keyword, the next `{ ... }` block is captured as raw text in a single `TOK_ASM_BODY` token and is not tokenized. This applies both to top-level `asm(...) -> { ... };` declarations and to `asm { ... };` statements.

#### Memory Operation Names
`malloc`, `calloc`, `realloc`, `free`, `deref`, `addr`, `offset`, `store`, `cleanup`, and `stackalloc` are not reserved words. The tokenizer produces a memory-operation token only when the name is followed by `(`. Anywhere else the name is an ordinary identifier, so `int32 offset = 4;` and `value.store(5)` tokenize as expected.

#### Comments
Line comments (`// ...`) and block comments (`/* ... */`) are skipped together with whitespace and produce no tokens.

#### Numeric Literals
Integer literals may be decimal, hexadecimal (`0xFF`), binary (`0b1010`), or octal (`0o77`), and digits may be separated with `_`.

## Data Structures

### Token
```c
typedef struct {
    TokenType   type;
    const char *start;   // Pointer into source
    size_t      length;
    int         line;
    int         column;
} Token;
```

### Tokenizer State
```c
typedef struct {
    const char *source;
    const char *current;
    int         line;
    int         column;
    int         template_depth;
    int         interpolation_brace_depth[TOKENIZER_MAX_TEMPLATE_DEPTH];
    int         asm_body_pending;
    TokenizerError error;
    bool           has_error;
} Tokenizer;
```

When scanning fails the tokenizer returns a `TOK_ERROR` token. `tokenizer_get_error()` returns the recorded error and `tokenizer_format_error()` renders it into a buffer.

## Usage

```c
Tokenizer t;
tokenizer_init(&t, source_code);

Token tok;
while ((tok = tokenizer_next(&t)).type != TOK_EOF) {
    // Process token
}
```

## Design Notes

- The tokenizer is a single-pass, forward-only scanner
- It does not backtrack; it only peeks ahead without consuming input
- Source positions are tracked for error reporting
- It operates directly on the source string without copying; each token points into the source
