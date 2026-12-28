# Contributing to Calynda

Thank you for your interest in contributing to Calynda! We welcome contributions from developers of all experience levels. Whether you're fixing a typo, reporting a bug, or proposing a new language feature, your contributions help make Calynda better for everyone.

If you have any questions or concerns about contributing, please reach out to [amicharski@outlook.com](mailto:amicharski@outlook.com) and I'll be glad to help.

## Code of Conduct

By participating in this project, you agree to maintain a respectful and collaborative environment. We're building Calynda together as a community.

This project is licensed under the [MIT License](LICENSE). All contributions will be made under the same license.

## Prerequisites

Before contributing, make sure you have the following tools installed:

- **gcc** 12.2 or later
- **make**
- **Node.js** 18 or later and **npm** 9 or later (only needed for MCP server and VS Code grammar work; CI uses Node.js 20)

For installation and initial setup instructions, see the [README.md](README.md).

## Repository Structure

This is a monorepo containing three main components:

| Component | Path | Description |
|-----------|------|-------------|
| **Compiler** | [`compiler/`](compiler/) | C compiler, runtime, and CLI |
| **MCP Server** | [`mcp-server/`](mcp-server/) | Model Context Protocol server for AI assistant integration |
| **VS Code Extension** | [`vscode-calynda/`](vscode-calynda/) | Syntax highlighting extension for VS Code |

Most language and compiler contributions will be in the `compiler/` directory. The MCP server and VS Code extension support tooling and editor integration.

## Development Workflow

Here's the basic workflow for contributing:

1. **Fork and clone** the repository
2. **Create a feature branch** for your changes
3. **Make your changes** with corresponding tests
4. **Run the test suite** to ensure everything passes
5. **Update documentation** as needed
6. **Submit a pull request** with a clear description

### Running Tests

To run the full compiler test suite:

```sh
make -C compiler test
```

`make -C compiler test` runs, in order:

- the 21 unit-test binaries (tokenizer, AST, parser, semantic analysis, each IR dump, runtime, assembly emission, native build, CLI, CAR)
- the end-to-end suite in [`compiler/tests/e2e`](compiler/tests/e2e), which compiles and runs real programs
- the tool checks in `compiler/tests/tools/check_surface.sh`, which test `calynda check` and `calynda surface` and compare the reserved words in `compiler/calynda.ebnf` with the compiler's
- a size budget for the `calynda` binary
- a check that the boot runtime's exported helpers match the list the compiler keeps

`./compiler/run_tests.sh` does a clean build first, builds the AArch64 and RISC-V 64 runtimes when the cross compilers are installed, and then runs `make test`.

Individual test binaries are available in `compiler/build/` and can be run directly:

```sh
./compiler/build/test_parser
./compiler/build/test_type_checker
./compiler/build/test_mir_dump
```

The end-to-end suite and the tool checks can be run on their own with `make -C compiler e2e` and `make -C compiler tools-test`.

## Testing Requirements

**Testing is mandatory for all code contributions.** Here are the requirements:

- **New features** must include test coverage in [`compiler/tests/`](compiler/tests/)
- **Bug fixes** must include regression tests that would have caught the bug
- Tests must cover both **success cases** and **error/diagnostic cases**
- All existing tests must continue to pass

The unit tests live under `compiler/tests/`, grouped by stage. For example:
- the parser (`src/parser/`) has tests in `tests/frontend/parser/`
- the type checker (`src/sema/type_checker/`) has tests in `tests/sema/checker/`

Follow the existing test patterns when adding new test cases.

### End-to-End Tests

**New language behaviour should get an end-to-end test.** Each `.cal` file in `compiler/tests/e2e` is a complete program that declares what it expects in comments at the top of the file:

```cal
// expect-stdout: 5
// expect-exit: 0
import io.stdlib;

start(string[] args) -> {
    stdlib.print(2 + 3);
    return 0;
};
```

The directives are:

| Directive | Meaning |
|-----------|---------|
| `// expect-stdout: <line>` | An expected line of standard output. Repeat it for more lines. |
| `// expect-exit: <n>` | The expected exit status (default 0). |
| `// expect-error: <text>` | Compilation must fail and print `<text>`. |
| `// expect-runtime-error: <text>` | The program must print `<text>` on standard error. |
| `// max-size: <bytes>` | The executable must not be larger than this. |
| `// targets: <t> [<t>...]` | Only run on these targets (default: all). |
| `// xfail: <reason>` | A known failure. A pass is reported as an error. |

The header of [`compiler/tests/e2e/run.sh`](compiler/tests/e2e/run.sh) is the reference. Programs that are run are built once per GC backend. AArch64 and RISC-V 64 programs run under `qemu-user` when the cross compiler and runtime archive are present; otherwise their assembly is assembled with `clang` when it can target them.

## Coding Standards

### Compiler (C)

- **Standard**: C11 (`-std=c11`)
- **Warnings**: Code must compile cleanly with `-Wall -Wextra -pedantic`
- **Style**: Match the existing code style in the project
- Write clear, readable code with appropriate comments for complex logic

### MCP Server (TypeScript)

- Follow standard TypeScript conventions
- Match the existing code style in the `mcp-server/` directory

### VS Code Extension

- Follow [VS Code extension guidelines](https://code.visualstudio.com/api/references/extension-guidelines)
- Match the existing patterns in `vscode-calynda/`

### Commit Messages

Write clear, descriptive commit messages that explain what changed and why. There's no strict format requirement—just make sure your messages are helpful to reviewers and future maintainers.

## Grammar Policy

The file [`compiler/calynda.ebnf`](compiler/calynda.ebnf) is the only grammar and describes the language the compiler accepts. Change it only together with the compiler change it describes.

A grammar change is complete when it meets all of these criteria:

1. **Parser-complete**: The parser fully supports the feature
2. **Semantically specified**: Type checking and semantic analysis are complete
3. **Tested**: Unit tests and an end-to-end test exist
4. **Mirrored**: Changes are reflected across the compiler pipeline, tooling, and documentation

`make -C compiler test` compares the reserved-word lists in section 10 of the grammar with the compiler's, so a keyword added in one place and not the other fails the build.

**If in doubt, ask first.** Open an issue to discuss grammar changes before implementing them.

## Where the Language Surface Is Defined

Keywords, value types, and builtins are each defined once, in `compiler/src/surface/`:

| File | Defines |
|------|---------|
| `keywords.def` | Every reserved word that is not a type name |
| `types.def` | The value types: runtime type tags, primitive names, widths, signedness, and alias spellings |
| `builtins.def` | Builtin functions, builtin types, the memory operations, the members of `io.stdlib`, and `num` |

The tokenizer, parser, symbol table, type checker, lowering, runtime, and `calynda surface` all read these files. To add a keyword, type, or builtin, edit the `.def` file rather than adding a list elsewhere. The MCP server's knowledge lists and the VS Code grammar's word lists are generated from `calynda surface` (`npm run sync` in `mcp-server/`, `node scripts/sync-grammar.mjs` in `vscode-calynda/`), so regenerate them after changing the surface.

The version number is defined once, in the top-level [`VERSION`](VERSION) file. The compiler, both `package.json` files, and the release workflow read it.


## How the Compiler Is Built

`compiler/Makefile` discovers sources; nothing is listed by hand.

- A `.c` file anywhere under `compiler/src/` is compiled into `build/libcalynda.a`, which the compiler, the developer tools, and every test binary link against. Files under `src/runtime/` go into the runtime archives instead, and files with a `main` (`src/cli/calynda.c`, `src/cli/tools/`) become programs.
- A test file named `test_<suite>_<n>.c` joins the binary `build/test_<suite>`. The build stops if a file under `tests/` belongs to no suite.
- Objects all go in `build/`, so file names must be unique across `src/` and `tests/`.
- `compiler/src/support/` holds the utilities every stage shares: the growable array (`calynda_reserve_items`), growable text (`CalyndaText`), the file reader, and `CalyndaDiagnostic`, the one error type the stages after the parser report with. Use these rather than adding a stage-local copy.
- `compiler/src/backend/machine/machine_opcodes.def` lists every instruction the machine layer may produce, and `MachineOperandKind` in `machine.h` lists every kind of operand. The back ends switch over both with no default (`asm_emit_opcodes.c`, `asm_emit_machine_operand.c`), so a new opcode or operand kind does not compile until every back end says what to do with it.

## Source Layout

Compiler sources are grouped by pipeline stage under `compiler/src/`, and each stage directory has a README describing its modules. Split a file where a module boundary exists, at function boundaries, into real `.c` files with a shared internal header. There is no line limit on files.

## Language Feature Contributions

### Process for Proposing New Features

**Always open an issue for discussion first** before implementing language features. This helps ensure:

- The feature aligns with Calynda's design philosophy
- There's community consensus on the approach
- We avoid duplicate or conflicting efforts

### Design Philosophy

When proposing features, keep Calynda's philosophy in mind:

1. **Java-first, C-second**: Prefer Java-like syntax first, then C-like syntax when Java conventions don't apply
2. **Simplicity**: Keep the language approachable for developers coming from Java 8 or C
3. **External adapter principle**: Features that can live in external C or assembly adapters may be unnecessary in the core language

### Breaking Changes

Breaking changes to the language or CLI require **explicit discussion and approval**. Open an issue to discuss the change, its impact, and migration strategy before implementing it.

## Documentation Requirements

**All user-visible changes must be documented.** This includes:

- ✅ New features
- ✅ Bug fixes that affect behavior
- ✅ Breaking changes
- ✅ Command-line interface changes

### Where to Document

1. **[CHANGELOG.md](CHANGELOG.md)**: Add entries for all user-visible changes to the `Unreleased` section at the top
2. **Relevant .md files**: Update architecture docs if you change compiler pipeline stages
3. **README files**: Update CLI usage documentation if you change tool behavior
4. **Code comments**: Document complex logic and design decisions in the code itself

## Pull Request Process

1. **Check existing issues**: See if there's already discussion on your topic
2. **Open an issue**: For features or significant changes, discuss the approach first
3. **Create a feature branch**: Work in a branch off `master`
4. **Implement changes with tests**: Write code and tests together
5. **Run the test suite**: Ensure all tests pass with `./compiler/run_tests.sh`
6. **Update CHANGELOG.md**: Document user-visible changes in the `Unreleased` section
7. **Submit pull request**: Write a clear description of what changed and why
8. **Code review**: Maintainers will review on a best-effort basis (no strict timeline)
9. **Address feedback**: Make requested changes if needed
10. **Merge**: Once approved, your PR will be merged

### What to Include in Your PR Description

- What problem does this solve?
- What approach did you take?
- Are there any breaking changes?
- What testing did you do?
- Screenshots or example output (if applicable)

## Debugging and Inspection Tools

The compiler includes several tools for inspecting compiler internals. Each one has its own make target:

| Tool | Description |
|------|-------------|
| `dump_ast` | Display the parsed Abstract Syntax Tree |
| `dump_semantics` | Show semantic analysis results (scopes, types, symbol resolution) |
| `emit_asm` | Generate assembly code |
| `emit_bytecode` | Print a text dump of portable bytecode |
| `build_native` | Build a native executable |

Build a specific tool:

```sh
make -C compiler dump_ast
```

These tools are useful when debugging compiler changes or understanding how the pipeline transforms code. For everyday checks, `calynda check <file>` reports a program's errors and warnings without building it, and `calynda asm` and `calynda bytecode` print the generated assembly and the bytecode dump.

## Questions and Support

- **Bug reports**: Open an issue on GitHub
- **Feature discussions**: Open an issue to discuss before implementing
- **General questions**: Email [amicharski@outlook.com](mailto:amicharski@outlook.com)

We're here to help! Don't hesitate to ask if you're unsure about anything.

---

Thank you for contributing to Calynda! 🚀
