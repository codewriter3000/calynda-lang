# Command-Line Interface (CLI)

## Overview

This directory implements the `calynda` command. It parses the command line, runs the compiler pipeline on a `.cal` file or a `.car` archive, prints diagnostics, and links native executables.

`calynda help` prints the authoritative usage text. This document follows it.

## Commands

```text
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

`--help` and `-h` are the same as `help`, and `--version` is the same as `version`.

`build`, `run`, `asm` and `check` accept a `.cal` file or a `.car` archive. `bytecode` accepts a `.cal` file only.

### `build`

Builds a native executable.

```sh
calynda build hello.cal -o hello
```

Without `-o`, the output is `build/<name>`, where `<name>` is the source file name without its extension. The `build` directory is created if it does not exist.

The compiler writes the assembly to a temporary file (in `$TMPDIR`, or `/tmp`), and links it with `gcc` against a runtime archive. If linking fails, the assembly file is kept and its path is printed.

Executables are linked with `--gc-sections` and stripped. `--debug` keeps the symbols. A `boot` program is linked with `-nostdlib -static` against the boot runtime and is neither stripped nor section-collected. Before linking a `boot` program, the compiler reports each language feature the program uses that the boot runtime does not provide.

### `run`

Builds a temporary executable, runs it with the arguments that follow the source path, and deletes it. The exit status of `calynda run` is the exit status of the program.

```sh
calynda run hello.cal world
```

### `pack`

Packs the `.cal` files under a directory into a `.car` archive. Without `-o`, the archive is written to `project.car`.

```sh
calynda pack ./src -o mylib.car
```

The archive format is described in [../car/README.md](../car/README.md).

### `asm`

Prints the assembly that `build` would link to standard output.

```sh
calynda asm --target aarch64 hello.cal
```

### `bytecode`

Prints a text dump of the program's `portable-v1` bytecode to standard output. There is no bytecode runner and no binary bytecode file. A program that contains an `asm` function is rejected. See [../bytecode/README.md](../bytecode/README.md).

### `check`

Reports a program's errors and warnings without building it. `check` runs the whole compiler as far as assembly text, so it finds everything `build` would find, including the boot-runtime limits of a `boot` program. It does not link.

```sh
calynda check hello.cal
calynda check --json hello.cal
calynda check - < hello.cal
```

`-` reads the program from standard input. The exit status is 0 when the program has no errors and 1 otherwise. Warnings do not change the exit status.

With `--json`, the result is printed to standard output as one object:

```json
{
  "file": "err.cal",
  "ok": false,
  "target": "x86_64",
  "diagnostics": [
    {"severity": "error", "stage": "type", "message": "Cannot assign expression of type int32 to local 's' of type string.", "line": 6, "column": 16, "endColumn": 18, "related": {"line": 6, "column": 12}}
  ],
  "symbols": []
}
```

Each diagnostic has a `severity` and a `message`, and where they are known a `stage`, a position (`line`, `column`, `endColumn`) and a `related` location. `symbols` lists the program's top-level declarations with their names, kinds, types or return types, parameter names and positions. The MCP server's `analyze_calynda_code` and `validate_calynda_types` tools call this command.

### `surface`

Prints the language surface as JSON: `keywords`, `types`, `typeAliases`, `constraintTypes`, `builtinTypes`, `builtinFunctions`, `memoryOperations`, `moduleMembers` and `targets`, together with the compiler's name and version. The lists come from `../surface/keywords.def`, `types.def` and `builtins.def`. The MCP server's knowledge lists and the VS Code grammar's word lists are generated from this output.

### `help` and `version`

`help` prints the usage text. `version` prints `calynda <version>`. The version comes from the `VERSION` file at the top of the repository, which the Makefile passes to the compiler as `CALYNDA_VERSION_STRING`.

## Compiler Options

These options are accepted by `build`, `run`, `asm` and `check`, before the source path.

| Option | Meaning |
|--------|---------|
| `--strict-race-check` | Treat data-race warnings as errors. |
| `--manual-bounds-check` | Force manual memory operations through checked helpers. |
| `--no-performance-warnings` | Disable non-fatal performance warnings. |
| `--performance-advisories` | Enable minor performance advisories. |
| `--size-focus` | Prefer smaller lowering paths and keep strong size advisories. |
| `--debug` | Keep symbols in the executable. Executables are stripped by default. |
| `--target T` | Target `x86_64`, `aarch64`, or `riscv64`. |
| `--archive path.car` | Add a dependency CAR archive. May be repeated. |
| `--archive-path dir` | Add all `.car` files from a dependency directory. |
| `--gc marksweep\|legacy` | Select the GC backend. The default is `marksweep`. |
| `--gc-plugin path.a` | Use a custom GC backend archive. |

The warnings and advisories are catalogued in [../../WARNINGS_AND_ADVISORIES.md](../../WARNINGS_AND_ADVISORIES.md).

## Runtime Archives and Linking

The runtime archive is looked up in the directory that contains the `calynda` executable. The name depends on the kind of program, the GC backend and the target:

| Program | x86_64 | AArch64 | RISC-V 64 |
|---------|--------|---------|-----------|
| Hosted, `--gc marksweep` (default) | `calynda_runtime_ms.a` | `calynda_runtime_ms_aarch64.a` | `calynda_runtime_ms_riscv64.a` |
| Hosted, `--gc legacy` | `calynda_runtime.a` | `calynda_runtime_aarch64.a` | `calynda_runtime_riscv64.a` |
| `boot` | `calynda_runtime_boot.a` | `calynda_runtime_boot_aarch64.a` | `calynda_runtime_boot_riscv64.a` |

`--gc-plugin path.a` replaces the hosted archive with the given one. It has no effect on a `boot` program.

The link command is `gcc` for x86_64, `aarch64-linux-gnu-gcc` for AArch64 and `riscv64-linux-gnu-gcc` for RISC-V 64. `native_link.c` is the only place that builds the link command, and both `calynda` and the `build_native` tool use it.

## Diagnostics

Errors and warnings are printed to standard error with the file, line and column, the kind of diagnostic, the source line, and a marker under the reported span. A related location is added when there is one.

```text
err.cal:6:16: type error: Cannot assign expression of type int32 to local 's' of type string.
 5 | start(string[] args) -> {
 6 |     string s = add(1, 2);
   |                ^^^
   note: related location at 6:12.
```

Warnings and advisories use the same layout with `warning:` or `advisory:` in place of the error kind, and do not stop the build.

## Exit Status

| Status | Meaning |
|--------|---------|
| 0 | Success. |
| 1 | The program has errors, or assembly or linking failed. |
| 64 | The command line is wrong. The usage text is printed. |
| 66 | An input file or archive could not be read. |

`calynda run` returns the program's own exit status once the program has been built.

## Pipeline

```text
source (.cal, or the files of a .car)
  -> tokenizer -> parser -> AST
  -> symbol table -> type resolution -> type checker
  -> HIR -> MIR
       -> bytecode program -> text dump            (calynda bytecode)
       -> LIR -> codegen plan -> machine program
            -> assembly text                       (calynda asm, calynda check)
            -> gcc + runtime archive -> executable (calynda build, calynda run)
```

## Layout

- **`calynda.c`**: `main` and the command table.
- **`calynda_commands.c`**: The `build`, `run`, `pack`, `asm` and `bytecode` commands, the usage text, compiler-option parsing, loading of `--archive` dependencies, and the choice of runtime archive.
- **`calynda_check.c`**: The `check` and `surface` commands.
- **`calynda_compile.c`**: Runs the pipeline from source to a machine program or a bytecode program, and holds the option state the rest of the compiler reads.
- **`calynda_diagnostics.c`**: Prints diagnostics, and captures them for `check --json`.
- **`calynda_utils.c`**: File reading, temporary files, locating the executable's directory, and running child processes.
- **`native_link.c`, `native_link.h`**: The link driver and the boot-runtime preflight check.
- **`calynda_metadata.h`**: The CLI name and version line. The version string is supplied by the build.
- **`calynda_internal.h`**: Declarations shared by the files above.
- **`car/`**: Compilation of `.car` archives: merging the archive's files and their imports into one program.
- **`tools/`**: Stand-alone developer tools with their own `main`: `dump_ast`, `dump_semantics`, `emit_asm`, `emit_bytecode` and `build_native`. Each has a make target of the same name in `compiler/Makefile`.
