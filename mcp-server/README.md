# Calynda MCP Server

A [Model Context Protocol](https://modelcontextprotocol.io/) (MCP) server that enables AI assistants to deeply understand and work with the [Calynda](../README.md) programming language.

The server has no parser or type checker of its own. Its analysis and validation tools run the real compiler (`calynda check --json`) and return the compiler's diagnostics, so a program the server calls valid is one that builds. Its keyword, type and builtin lists and its grammar resource are generated from the compiler, and its tests compile every example it hands out.

## Overview

This MCP server provides AI assistants with comprehensive knowledge of Calynda, including:

- **Code analysis** — the compiler's errors, warnings and advisories with positions, and the program's top-level declarations with their types
- **Diagnostic explanation** — explanations for the warning and advisory families
- **Type validation** — whether the compiler accepts a program
- **Code completion** — keyword, type and builtin suggestions
- **Syntax explanation** — explanations of language features
- **Compiler architecture explanation** — pipeline stages, source tree, and build targets
- **Code examples** — searchable library of common patterns
- **Code formatting** — whitespace clean-up

## Installation

### Prerequisites

- Node.js 18 or later
- npm 9 or later
- A built `calynda` compiler. From the repository root: `make -C compiler calynda`

The server looks for the compiler in this order:

1. the path in the `CALYNDA_BIN` environment variable
2. `../compiler/build/calynda`, relative to the `mcp-server` directory
3. `calynda` on `PATH`

Without a compiler, `analyze_calynda_code` and `validate_calynda_types` return an error that says how to provide one. The other tools do not need it.

### Build from Source

```sh
cd mcp-server
npm install
npm run build
```

The compiled server will be at `dist/index.js`.

## Configuration

### Claude Desktop

Add the following to your Claude Desktop configuration file:

**macOS**: `~/Library/Application Support/Claude/claude_desktop_config.json`
**Windows**: `%APPDATA%\Claude\claude_desktop_config.json`

```json
{
  "mcpServers": {
    "calynda": {
      "command": "node",
      "args": ["/path/to/calynda-lang/mcp-server/dist/index.js"],
      "env": { "CALYNDA_BIN": "/path/to/calynda" }
    }
  }
}
```

The `env` entry is only needed when the compiler is not at `../compiler/build/calynda` or on `PATH`.

### Continue (VS Code Extension)

Add to your `.continue/config.json`:

```json
{
  "mcpServers": [
    {
      "name": "calynda",
      "command": "node",
      "args": ["/path/to/calynda-lang/mcp-server/dist/index.js"]
    }
  ]
}
```

### Any MCP-Compatible Client

The server uses **stdio transport** by default, which is compatible with all standard MCP clients.

```sh
node /path/to/calynda-lang/mcp-server/dist/index.js
```

## Available Tools

### `analyze_calynda_code`

Run the compiler over Calynda source code and return its top-level declarations and every error, warning and advisory.

**Input:**
- `code` (string, required) — The Calynda source code to analyze
- `target` (string, optional) — `x86_64` (default), `aarch64`, or `riscv64`

**Output:** A JSON object with these fields:

- `symbols` — the top-level declarations by name, each with its type (for a function, `(parameters) -> return type`)
- `declarations` — the same declarations with kind, position, and flags
- `diagnostics` — formatted errors, warnings and advisories from every stage after parsing
- `diagnosticDetails` — the same diagnostics as structured entries (severity, message, stage, position, related location)
- `parseErrors` and `parseErrorDetails` — the parse errors, in the same two forms

There is no `ast` field. Warnings and advisories that match the diagnostics catalog include its explanations in `catalogMatches`. The compiler reports declarations only for a program it accepts.

**Example:**
```json
{
  "tool": "analyze_calynda_code",
  "arguments": {
    "code": "start(string[] args) -> {\n  return 0;\n};"
  }
}
```

---

### `explain_calynda_syntax`

Explain Calynda language features and syntax with examples.

**Input:**
- `topic` (string, required) — Feature name or code snippet (e.g., `"lambda"`, `"int32"`, `"template literal"`)

**Output:** Detailed explanation with code examples.

**Example:**
```json
{
  "tool": "explain_calynda_syntax",
  "arguments": {
    "topic": "template literal"
  }
}
```

---

### `explain_calynda_diagnostic`

Explain a current Calynda warning or advisory by name, partial text, or message fragment.

**Input:**
- `diagnostic` (string, required) — Warning/advisory text, name, or partial message

**Output:** Explanation of when the diagnostic appears, why it is discouraged, and preferred alternatives.

**Example:**
```json
{
  "tool": "explain_calynda_diagnostic",
  "arguments": {
    "diagnostic": "length will be determined at runtime"
  }
}
```

---

### `complete_calynda_code`

Suggest the keywords, types and builtins that start with the word at the cursor position.

**Input:**
- `code` (string, required) — The Calynda source code context
- `cursorOffset` (number, required) — Cursor position as character offset

**Output:** List of completion suggestions with labels and documentation.

**Example:**
```json
{
  "tool": "complete_calynda_code",
  "arguments": {
    "code": "int",
    "cursorOffset": 3
  }
}
```

---

### `validate_calynda_types`

Check Calynda code with the compiler: parsing, type checking and code generation.

**Input:**
- `code` (string, required) — The Calynda source code to check
- `target` (string, optional) — `x86_64` (default), `aarch64`, or `riscv64`

**Output:** `valid`, which is true only if the program would build, plus formatted `errors`, `warnings`, `info`, and parallel structured `errorDetails` / `warningDetails` / `infoDetails` entries. Matching diagnostics include catalog explanations in `catalogMatches`.

The code must be a complete program with a `start` or `boot` entry point; a fragment is reported as an error for that reason.

**Example:**
```json
{
  "tool": "validate_calynda_types",
  "arguments": {
    "code": "start(string[] args) -> {\n  int32 x = 42;\n  string s = x;\n  return 0;\n};"
  }
}
```

---

### `get_calynda_examples`

Get example code for specific Calynda features or patterns.

**Input:**
- `feature` (string, optional) — Feature or pattern name (e.g., `"lambda"`, `"array"`)
- `tags` (string[], optional) — Filter by tags

**Output:** Matching examples with descriptions and code.

**Example:**
```json
{
  "tool": "get_calynda_examples",
  "arguments": {
    "feature": "template literal"
  }
}
```

---

### `format_calynda_code`

Clean up the whitespace of Calynda code: line endings become `\n`, trailing whitespace is removed, and the text ends with one newline. It does not re-indent or change spacing inside a line.

**Input:**
- `code` (string, required) — The Calynda source code

**Output:** The cleaned code string.

**Example:**
```json
{
  "tool": "format_calynda_code",
  "arguments": {
    "code": "int32 add = (int32 a, int32 b) -> a + b;   \r\n"
  }
}
```

---

### `explain_compiler_architecture`

Explain the compiler's pipeline stages, source tree, build targets, or bytecode ISA.

**Input:**
- `topic` (string, required) — For example `"pipeline"`, `"HIR"`, `"MIR"`, `"bytecode"`, `"backend"`, `"build"`, `"source tree"`, `"codegen"`, `"runtime"`

**Output:** Explanation text.

**Example:**
```json
{
  "tool": "explain_compiler_architecture",
  "arguments": {
    "topic": "MIR"
  }
}
```

## Available Resources

Resources provide reference documentation accessible to the AI assistant.

| URI | Description |
|-----|-------------|
| `calynda://grammar` | The grammar, a copy of `compiler/calynda.ebnf` |
| `calynda://types` | Type system documentation for all built-in types |
| `calynda://keywords` | All reserved words and keywords |
| `calynda://examples` | Code examples for common patterns |
| `calynda://architecture` | Compiler pipeline, source tree, and build target reference |
| `calynda://bytecode` | Reference for the portable bytecode that `calynda bytecode` prints |
| `calynda://diagnostics` | Current warning/advisory catalog with explanations |

## Available Prompts

Prompt templates guide the AI assistant when working on specific tasks.

### `write-calynda-function`

Template for writing Calynda functions.

**Arguments:**
- `task` (required) — Description of what the function should do
- `returnType` (optional) — The return type of the function

### `debug-calynda-code`

Template for debugging Calynda code.

**Arguments:**
- `code` (required) — The Calynda code to debug
- `problem` (optional) — Description of the problem or error

### `convert-to-calynda`

Template for converting code from other languages to Calynda.

**Arguments:**
- `code` (required) — The source code to convert
- `sourceLanguage` (optional) — The source language (e.g., `Python`, `JavaScript`, `C`)

### `explain-compiler-stage`

Template for explaining a compiler pipeline stage.

**Arguments:**
- `stage` (required) — The pipeline stage to explain (e.g., `tokenizer`, `parser`, `HIR`, `MIR`, `LIR`, `codegen`, `bytecode`)

## Usage Examples

### Analyzing a Calynda File

Ask your AI assistant:
> "Analyze this Calynda code and tell me if there are any issues: ..."

The assistant will use `analyze_calynda_code` to run the compiler on your code.

### Learning the Language

Ask:
> "Explain how lambdas work in Calynda"

The assistant will use `explain_calynda_syntax` to provide a detailed explanation with examples.

### Getting Started

Ask:
> "Show me a hello world example in Calynda"

The assistant will use `get_calynda_examples` to retrieve the hello world pattern.

### Converting Code

Use the `convert-to-calynda` prompt:
> "Convert this Python function to Calynda: def add(a, b): return a + b"

## Development

### Project Structure

```
mcp-server/
├── src/
│   ├── index.ts                 # MCP server entry point; registers tools, resources, prompts
│   ├── compiler.ts              # Finds the calynda binary and runs `calynda check --json`
│   ├── tools/                   # Tool implementations
│   │   ├── analyzer.ts          # analyze_calynda_code
│   │   ├── validator.ts         # validate_calynda_types
│   │   ├── explainer.ts         # explain_calynda_syntax, explain_compiler_architecture
│   │   ├── diagnostics.ts       # explain_calynda_diagnostic
│   │   ├── completer.ts         # complete_calynda_code
│   │   ├── examples.ts          # get_calynda_examples
│   │   └── formatter.ts         # format_calynda_code
│   ├── resources/               # Resource implementations
│   │   ├── grammar.ts
│   │   ├── types.ts
│   │   ├── keywords.ts
│   │   ├── examples.ts
│   │   ├── architecture.ts
│   │   ├── bytecode.ts
│   │   └── diagnostics.ts
│   ├── prompts/
│   │   └── index.ts             # Prompt templates
│   ├── analyzer/
│   │   └── diagnostics.ts       # Turns compiler diagnostics into reports with catalog matches
│   └── knowledge/               # Language knowledge base
│       ├── generated/           # Written by `npm run sync`; do not edit
│       │   ├── surface.ts       # Output of `calynda surface`
│       │   └── grammar.ts       # Copy of compiler/calynda.ebnf
│       ├── keywords.ts          # Keyword, type and builtin lists, derived from generated/surface.ts
│       ├── types.ts             # Type documentation
│       ├── grammar.ts           # Grammar resource text
│       ├── examples.ts          # Code examples
│       ├── examples-v3.ts       # More code examples
│       ├── architecture.ts      # Compiler architecture notes
│       ├── architecture-stages.ts
│       ├── bytecode.ts          # Bytecode reference
│       └── diagnostics.ts       # Warning and advisory catalog
├── scripts/
│   └── sync-from-compiler.mjs   # Regenerates src/knowledge/generated/
├── tests/
│   └── regression.js            # Regression tests, run by `npm test`
├── dist/                        # Compiled output
├── package.json
└── tsconfig.json
```

### Scripts

```sh
npm run build    # Compile TypeScript to JavaScript
npm run sync     # Regenerate src/knowledge/generated/ from the compiler
npm test         # Build, then run tests/regression.js
npm run watch    # Watch mode for development
npm run dev      # Run server in development mode
```

`npm run sync` runs `scripts/sync-from-compiler.mjs`. It writes `src/knowledge/generated/surface.ts` from `calynda surface` and `src/knowledge/generated/grammar.ts` from `compiler/calynda.ebnf`, and sets the version in `package.json` to the compiler's (the top-level `VERSION` file). Run it after any change to the compiler's keywords, types, builtins, or grammar. `node scripts/sync-from-compiler.mjs --check` fails if the generated files are out of date; CI runs it.

`npm test` needs a built compiler. `tests/regression.js` checks that the generated surface matches `calynda surface`, exercises the tools, and compiles every example the server hands out.

### Extending

To add new tools, resources, or prompts:

1. Add the implementation in the appropriate `src/` subdirectory
2. Register it in `src/index.ts`
3. Run `npm test` to compile and run the regression tests

Do not add keyword, type or builtin lists by hand; read them from `src/knowledge/generated/surface.ts`. A new example must compile, because the tests compile all of them.

## Language Quick Reference

| Feature | Syntax |
|---------|--------|
| Entry point | `start(string[] args) -> { return 0; };` |
| Lambda (expression) | `int32 add = (int32 a, int32 b) -> a + b;` |
| Lambda (block) | `void log = (string s) -> { stdlib.print(s); exit; };` |
| Variable | `int32 x = 42;` or `var x = 42;` |
| Print | `stdlib.print(value);` after `import io.stdlib;` |
| Array | `int32[] nums = [1, 2, 3];` |
| Template literal | `` string s = `Hello ${name}`; `` |
| Cast | `float64 f = float64(myInt);` and, for narrowing, `int32 n = int32(myInt64);` |
| Ternary | `int32 abs = x < 0 ? -x : x;` |
| Throw | `throw "error message";` |
| Modifiers | `public final int32 MAX = 100;` |

## License

MIT — see [LICENSE](../LICENSE)
