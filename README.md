<p align="center">
    <img src="calynda-icon.svg" width="350" alt="Calynda logo">
</p>

<p align="center">
  <a href="https://github.com/codewriter3000/calynda-lang/actions">
    <img src="https://github.com/codewriter3000/calynda-lang/workflows/CI/badge.svg" alt="GitHub Build Status">
  </a>
</p>

---

Calynda is a compiled functional systems programming language. It targets Linux on x86_64, AArch64, and RISC-V 64, and can also emit a text dump of portable bytecode. The compiler is written in C and produces native executables directly from `.cal` source files. There is no separate standard library: the `io.stdlib` module is built into the compiler and provides `print` and `input`.

## Repository Layout

This is a monorepo. The packages are:

| Package | Description |
|---|---|
| [`compiler/`](compiler/) | C compiler, runtime, and CLI |
| [`mcp-server/`](mcp-server/) | MCP server for AI assistant integration |
| [`vscode-calynda/`](vscode-calynda/) | VS Code syntax highlighting extension |

## Compiler Pipeline

The compiler lowers source through the following stages:

- Recursive-descent parsing with source-aware diagnostics
- Semantic analysis: symbol resolution and type checking
- Lowering: AST → HIR → MIR → LIR → codegen plan → machine program → assembly

Two backend paths are supported:

- **Native**: emits x86_64, AArch64, or RISC-V 64 assembly and links a native executable
- **Bytecode**: prints a text dump of `portable-v1` bytecode. There is no bytecode runner and no binary file format.

There is no interpreter path. AST or IR interpretation is not part of the design.

## Language Features

- First-class lambdas with arrow syntax
- Function types, written like a lambda without the names: `(int32, int32) -> int32`. A function can be a parameter, a variable, a return value or an array element (`((int32) -> int32)[]`), and `type Handler = (string) -> void;` names one. A binding given a lambda is declared with what the lambda returns: `int32 inc = (int32 x) -> x + 1;` makes `inc` an `(int32) -> int32`.
- Homogeneous typed arrays, including fixed-size annotations such as `int32[4]` with semantic extent checks, and heterogeneous `arr<?>` arrays
- Tagged unions with constructor syntax and read-only `.tag` / `.payload` access
- Layout declarations for describing typed-pointer memory structures
- Unsafe manual memory management via `manual { ... };` and `manual checked { ... };`
- Typed pointers (`ptr<T>`) with `deref`, `store`, `offset`, and `addr` operations
- Memory operations (`malloc`, `calloc`, `realloc`, `free`, `deref`, `store`, `offset`, `addr`, `cleanup`, `stackalloc`) are only allowed inside a `manual` block. Their names are not reserved words, so `int32 offset = 4;` is an ordinary binding.
- Typed MMIO handles via `mmio<T>` and `mmio<T>.value` for volatile device access
- Barrier and cache-maintenance builtins: `fence()`, `cacheclean(address)`, `cachefinal()`
- Deferred cleanup via `cleanup(value, fn)`, which runs `fn(value)` when the enclosing manual scope exits, including on `return` and `throw` paths. `cleanup(pointer, free)` frees the pointer; any function that takes the value works too.
- Scope-local scratch storage via `stackalloc(size)`, reclaimed at manual-scope exit
- `manual checked` keeps a growable runtime bounds registry for safer pointer tracking
- Threading via `spawn`, `Thread`, `Future<T>`, and `Mutex`
- `Thread.join()` / `Thread.cancel()` and `Future<T>.get()` / `Future<T>.cancel()`
- `Atomic<T>` cells with `Atomic.new(value)`, `.load()`, `.store(value)`, and `.exchange(value)` for single-word values
- `thread_local` top-level bindings, which give every thread its own copy. The type must be a number, `bool` or `char`, the initial value must be a literal, and `thread_local` is not available in `boot` programs.
- Inline assembly declarations via `asm()` plus statement-level `asm { ... };` blocks
- Bare-metal entry point via `boot` for freestanding programs (see [BARE_METAL_GUIDE.md](BARE_METAL_GUIDE.md))
- Template literals with string interpolation
- Explicitly typed, non-`final` bindings may omit their initializer and receive a concrete default value
- Ternary expressions, member access, index access, and casts
- CAR source archives for bundling `.cal` files
- `throw` for error propagation
- Untyped `var` parameters. An untyped value carries its run-time type, which `typeof`, `isint`, `isfloat`, `isbool`, `isstring`, `isarray` and `issametype` report. It must be cast before arithmetic or comparison: `int32(x) + 1`.
- `|var` early-return parameters for non-local return values
- `num` as a parameter or return type that accepts any integer type (not floats)
- `arr<?>` as a parameter or storage type that accepts any array
- Variadic parameters: `(int32... nums)` receives the remaining arguments as one `int32[]`
- Top-level functions are values: they can be stored in a variable, passed as arguments, returned, and spawned. A variable that holds a function is declared with what the function returns, with its function type, or with `var`: `int32 held = inc;`, `(int32) -> int32 held = inc;` and `var held = inc;` all make `held` a function that `held(1)` calls and `held = dec;` changes.
- Default arguments are filled in when a function is called by the name it was declared with. A call through a variable, parameter or array element gives every argument.
- A top-level function is not a variable: `inc = dec;` is an error. Hold the function in a variable and change that.
- Lambdas capture enclosing locals by reference (writes are visible to the enclosing scope)
- `io.stdlib`, built into the compiler, with `print(value)` and `input()` / `input(prompt)`

The standard entry point is `start(string[] args)`. Bare-metal programs use `boot` instead.

For concurrency, `spawn` of a zero-argument `void` callable returns `Thread`; `spawn` of a zero-argument non-`void` callable returns `Future<T>`.

For heterogeneous arrays, indexed reads produce untyped values, indexed writes are rejected, and an extracted value must be cast before it is compared or used in arithmetic.

Some rules that are easy to trip over:

- Integers keep their declared width and wrap: `int8(300)` is 44. Implicit narrowing is an error, so `int32 i = someInt64;` must be written `int32(someInt64)`. `.length` is an `int64`. Widening is implicit.
- `float32` and `float64` work on all three targets. `%` on floats is an error.
- `string + string` concatenates, and `==` on strings compares contents.
- `typeof` of an array ends in `[]` (`"int32[]"`), of an `arr<?>` is `"arr<?>"`, and of a function is `"function"`.
- Operands and arguments are evaluated left to right.
- Assigning to a member (`value.count = 5`) is an error. The exception is `.value` on an `mmio<T>`.
- An import must name `io.stdlib` or a package from an `--archive` dependency; an unknown module is an error. A package is used through its name (`import com.example.utils;` then `utils.twice(21)`), through an alias (`import com.example.utils as u;`), or by importing names from it (`import com.example.utils.{twice};`, `import com.example.utils.*;`).
- A float converted to an integer is truncated toward zero; a value out of range becomes the nearest 64-bit limit before narrowing, and NaN becomes 0, on every target.
- `stdlib.print` takes one argument. Use a template literal to combine values.
- Integer division or modulo by zero stops the program with `runtime: division by zero` and exit status 70.

Layout field types are restricted to scalar primitive types.

The full list of changes is in [CHANGELOG.md](CHANGELOG.md).

## Installation

For a normal user install:

```sh
sh ./compiler/install.sh
```

For a custom prefix:

```sh
sh ./compiler/install.sh --prefix /usr/local
```

The installer builds Calynda and installs:

- a `calynda` launcher in your bin directory
- the real CLI binary under `lib/calynda/`
- the runtime archives the compiler links programs against, beside that binary:
  - `calynda_runtime_ms.a`, the hosted runtime with the default mark-and-sweep GC
  - `calynda_runtime.a`, the hosted runtime with the legacy GC (`--gc legacy`)
  - `calynda_runtime_boot.a`, the freestanding runtime used by `boot` programs
  - the AArch64 and RISC-V 64 archives, when they have been built

If your install bin directory is not on `PATH`, the installer prints the export line to add to your shell profile.

## Build From Source

Requirements:

- `gcc`
- `make`
- standard Unix userland tools used by the build and install scripts

To build the CLI locally:

```sh
make -C compiler calynda
```

The default is an optimised release build. For an unoptimised build with debug info, use `make -C compiler DEBUG=1 calynda`.

The resulting compiler binary is:

```text
compiler/build/calynda
```

## Quick Start

Create a file named `hello.cal`:

```cal
import io.stdlib;

start(string[] args) -> {
    var render = (string name) -> `hello ${name}`;
    stdlib.print(render(args[0]));
    return 0;
};
```

Build it:

```sh
calynda build hello.cal -o hello
```

Run it:

```sh
./hello world
```

Without `-o`, the executable is written to `build/hello`; the `build` directory is created if needed.

Or compile and run in one step:

```sh
calynda run hello.cal world
```

## CLI

The current CLI commands are:

```text
calynda --version
calynda build [compiler options] <source> [-o output]
calynda run [compiler options] <source> [args...]
calynda pack <directory> [-o output.car]
calynda asm [compiler options] <source>
calynda bytecode <source.cal>
calynda check [--json] [compiler options] <source|->
calynda surface
calynda help
calynda version
```

What they do:

- `--version`: print the CLI version metadata
- `build`: compile a `.cal` or `.car` source input to a native executable
- `run`: build a temporary native executable and execute it
- `pack`: bundle a directory of `.cal` files into a `.car` archive
- `asm`: emit native assembly to stdout from a `.cal` or `.car` input
- `bytecode`: print a text dump of `portable-v1` bytecode to stdout (`.cal` input only; programs with `asm` functions are rejected)
- `check`: report a program's errors and warnings without building it. `--json` prints the diagnostics and the top-level declarations as JSON, and `-` reads the program from standard input.
- `surface`: print the language's keywords, types, aliases, builtins, memory operations, module members and targets as JSON, for tools
- `help`, `version`: print the usage text or the version

Compiler options for `build`, `run`, `asm` and `check` include `--strict-race-check`, `--manual-bounds-check`, `--no-performance-warnings`, `--performance-advisories`, `--size-focus`, `--debug`, `--target`, `--archive`, `--archive-path`, `--gc marksweep|legacy`, and `--gc-plugin path.a`.

Executables are stripped and linked with unused runtime code removed, so a minimal program is about 15 KB. Pass `--debug` to keep symbols. `boot` images are always linked unmodified.

Hosted builds default to the mark-and-sweep runtime archive. Pass `--gc legacy` to keep the append-only legacy runtime, or `--gc-plugin path.a` to link a custom GC backend archive.

## Grammar

The grammar lives in [compiler/calynda.ebnf](compiler/calynda.ebnf).

## Backend Model

- **Native**: AST → HIR → MIR → LIR → CodegenPlan → MachineProgram → assembly → linked executable
- **Bytecode**: AST → HIR → MIR → BytecodeProgram `portable-v1`

The bytecode dump is described in [bytecode_isa.md](bytecode_isa.md).

## Development

Run the full test suite:

```sh
make test
```

This is the same as `make -C compiler test`. It runs the unit-test binaries, the end-to-end programs under `compiler/tests/e2e`, the tool checks in `compiler/tests/tools/check_surface.sh`, a size budget, and a check of the boot runtime's exports.

`./compiler/run_tests.sh` does a clean build first, builds the AArch64 and RISC-V 64 runtimes when the cross compilers are installed, and then runs the same tests. The cross targets are executed under `qemu-user` when it is installed; otherwise their assembly is only assembled.

The version number is defined once, in the top-level [`VERSION`](VERSION) file. The compiler, both `package.json` files and the release workflow read it.

Useful compiler build targets:

```sh
make -C compiler calynda
make -C compiler build_native
make -C compiler emit_asm
make -C compiler emit_bytecode
make -C compiler test
make -C compiler clean
```

The local VS Code syntax extension lives under [vscode-calynda/README.md](vscode-calynda/README.md).

## MCP Server

An [MCP (Model Context Protocol)](mcp-server/README.md) server is included for AI assistants. Its analysis and type-validation tools run `calynda check --json`, so they report what the compiler reports, and it also provides syntax and diagnostic explanations, completion, examples, and formatting. It needs a built `calynda` binary.

See [mcp-server/README.md](mcp-server/README.md) for installation and configuration instructions.

## Current Limits

- Native compilation currently targets Linux x86_64 SysV ELF, with cross-compilation support for AArch64 and RISC-V 64.
- Final native linking currently uses `gcc`.
- `Atomic<T>` is currently limited to first-class single-word runtime values.
- Forced cancellation uses pthread cancellation semantics; `Thread.cancel()` / `Future<T>.cancel()` do not yet guarantee Calynda-level cleanup execution for `manual` or `manual checked` scopes.
- `thread_local` applies to top-level bindings only, not to locals.
- Function types match exactly, and two function values cannot be compared with `==`. A `boot` program cannot pass a function as a value.
- `print` and `input` are direct calls and cannot be stored in a variable or passed as a value.
- The runtime surface is deliberately small and only covers the helpers the compiler lowers to today.
- The bytecode backend prints a text dump only. There is no bytecode runner and no binary bytecode format.

## License

This project is licensed under the MIT License. See [LICENSE](LICENSE).
