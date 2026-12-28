# Unreleased

## Fixed

- **Printing or formatting an integer no longer crashes.** The runtime guessed a value's type by dereferencing it, so any non-zero multiple of 8 (`stdlib.print(8)`, `` `${16}` ``, `` `${fact(5)}` ``) was treated as an object pointer and segfaulted. The compiler now passes the static type to the runtime for templates, casts, and `print`.
- `bool` values format as `true` / `false` and `char` values as the character, instead of as integers.
- `++x` and `--x` compile (they failed with "failed to render native assembly") and store the new value back.
- `char` literals, integers wider than 32 bits, hex / binary / octal literals, and `_` digit separators assemble correctly.
- `string + string` and `+=` concatenate; `==` and `!=` on strings compare contents. Both used to operate on the string pointers.
- `value.store(x)` and other members spelled like keywords parse, so `Atomic<T>.store` is usable.
- `import io.stdlib.{print};` and `import io.stdlib.*;` work; they used to fail at link time or as an unresolved identifier.
- Integer division and modulo by zero stop with `runtime: division by zero` (exit 70) on every target. Previously x86-64 died with SIGFPE and AArch64 / RISC-V silently produced a value.
- AArch64 and RISC-V code generation: comparisons, `%`, frames larger than 256 bytes, 64-bit constants, and string literals containing commas all produced assembly that did not assemble.
- **Integers keep their declared width.** Arithmetic, casts, `+=` and `++` wrap to the type's width on every target: `int8(300)` is 44, a `uint8` holding 255 becomes 0 after `++`, `int32` overflow wraps instead of silently becoming a 64-bit value. Comparisons and division between signed and unsigned operands give the mathematically correct answer.
- `bool(n)` is exactly `true` or `false`, so `bool(2) == true`.
- **Untyped (`var`) values know their type.** `typeof`, `isint`, `isfloat`, `isbool`, `isstring`, `isarray` and `issametype` report the type of the value actually passed, not the word "external". This also applies to elements read from `arr<?>`.
- **Calls through an untyped value work for every result.** `int32(fn())` crashed when the function returned a multiple of 8. Arguments and results are now converted against the callee's real signature, and calling with the wrong number of arguments is a runtime error instead of undefined behaviour.
- **Nothing is truncated at 255 bytes.** Template literals, string concatenation, `print`, casts to `string` and `input` (previously capped at 4095 bytes per line) handle text of any length.
- Typed arrays print their elements (`[1, 2, 3]`) instead of `<array:3>`, including nested arrays and arrays of `bool`, `char`, `string` and unsigned integers.
- A `char`, `bool` or unsigned element of `arr<?>` formats and reports its own type instead of being treated as an `int32`; appending to `arr<?>` records the appended value's type.
- `[]` is accepted wherever an array is expected: `int32[] none = [];`, `count([])`, `arr<?> items = [];`.
- `offset`, `store`, `free`, `addr`, `deref`, `cleanup`, `malloc`, `calloc`, `realloc` and `stackalloc` are no longer reserved words. They are the memory operations only where they are called, so `int32 offset = 4;` and `value.store(5)` work. Calling one while the program also declares that name is an error that points at both.
- **Floating point works.** `float32` and `float64` (and the `float` / `double` spellings) compile on x86-64, AArch64 and RISC-V: literals, `+ - * /`, comparisons, unary minus, `++` / `--`, compound assignment, mixed integer and float arithmetic, casts in every direction, arrays, closures, unions, `arr<?>`, untyped values and `ptr<float32>` / `ptr<float64>`. Floats print with the fewest digits that read back as the same value, and always as a float (`2.0`, `0.1`, `1e+21`, `inf`, `nan`). Division by zero follows IEEE 754. `float32` arithmetic is correctly rounded to single precision.
- **`thread_local` works.** Each thread gets its own copy of the binding, starting from its initial value, on all three targets. A spawned function that uses one no longer triggers the data-race warning for a reason that was not true.
- **Operands are evaluated left to right.** In `total + bump()`, `f(count, next())`, `[n, grow()]` and `` `${n} ${bump()}` ``, a variable to the left was read after the call to its right had already changed it. `x += f()` now reads `x` before `f` runs.
- **Calls with more than six arguments** no longer corrupt the fourth argument on x86-64 when a later argument comes from a variable.
- **AArch64 and RISC-V read global variables correctly.** Reading a top-level binding produced the address of its storage instead of its value, so `counter + limit` added two addresses.
- **Values read through `ptr<int8>`, `ptr<int16>` and `ptr<int32>` keep their sign.** `deref` of a stored `-1` returned 255.
- `typeof` reports an array as its element type followed by `[]` in every case (`int32[]`), and the untyped array as `arr<?>`. It used to return `int32[3]`, `int32` or `arr<...1>` depending on where the array came from.
- `bool`, `char` and `string` can be cast: `int32(true)` is 1, `int32('x')` is 120, and `int32("12")` or `float64("2.75")` parse the text. The last two used to need an untyped value to work.
- **Variadic parameters work.** `(int32... nums)` receives every argument from that position on as one `int32[]` (possibly empty). Before, `nums` was just the first argument and the rest were dropped. A variadic parameter may follow parameters that have defaults.
- **A top-level function is a value.** `var f = add;`, passing `add` to an untyped parameter, `spawn worker`, and keeping functions in `arr<?>` failed at link time with an undefined `__calynda_pkg_add`. This includes `asm` functions, which are called with their declared parameter types. `typeof` of a function is `"function"`.
- `thread_local` accepts a type alias (`type Counter = int32;`).
- **Printing or formatting the result of a `num` function no longer crashes.** `stdlib.print(twice(4))` treated the integer as an object pointer. A `num` value is a 64-bit integer everywhere, and `typeof` reports it as `int64`.
- A lambda whose body is a call with no result, such as `(ptr<int32> p) -> free(p)`, compiles; it used to fail at link time with an undefined `calynda_unit__invalid_`.
- `calynda build program.cal` without `-o` creates the `build` directory it writes to instead of failing in the linker.
- `calynda bytecode` printed an array parameter's type from freed memory (`string[94324657019200]`); it prints `string[]`.
- **A function may be named like a register.** A function called `rax`, `x9`, `t0`, `sp` or anything starting with `bb` was miscompiled: each back end decided what an operand was from its spelling, so `call rax` became an indirect call and `call bbq` a jump to a label. What an operand is now comes from the instruction it is in.
- **`malloc`, `calloc`, `realloc` and `free` link on AArch64 and RISC-V.** Those two back ends emitted calls to `calynda_unit_malloc` and `calynda_unit_free`, which do not exist.
- Text inside a string literal that looks like an operand (`"code(start)"`) no longer affects which functions are kept or given a closure wrapper.
- An early-return argument (`f(return value)`) is now seen by capture analysis, the `spawn` race check and default-parameter validation; all three skipped it.
- **`boot` programs can use manual memory.** `addr`, `deref`, `store` and `offset` on `ptr<T>` (and `offset` on `mmio<T>`), `malloc`, `calloc`, `realloc`, `free`, `stackalloc` and the checked forms (`manual checked { }`, `ptr<T, checked>`) are provided by the freestanding runtime; they used to be rejected as needing the hosted one. The boot heap is a fixed region inside the image (64 KiB by default) that reuses freed blocks. A full heap, or a checked access outside its allocation, stops the machine with a trap, since a boot program has nowhere to print to. See the [bare-metal guide](BARE_METAL_GUIDE.md).
- **Function types.** A function's type is written like a lambda without the parameter names: `(int32, int32) -> int32`. It can be the type of a parameter, a variable, a return value, an array element (`((int32) -> int32)[]`), a union payload or a `type` alias. A function returned from a function, read out of an array or chosen with `? :` can now be called, with its arguments and result checked. Before, a function's type was its return type plus a "callable" mark, so `int32 held = inc;` made `held` an `int32`, `int32[] table = [inc, dec];` was accepted and typed parameters could not take a function at all.
- **A variable can hold a function under the function's return type.** `int32 held = inc;` reads like the function's own declaration, `int32 inc = (int32 x) -> x + 1;`, and means the same as `(int32) -> int32 held = inc;` or `var held = inc;`: `held` is a function, so `held(1)` calls it, `held = dec;` changes it, and `held + 1` is an error. The declared type must be exactly what the function returns.
- **Calling a top-level variable that holds a function.** `int32 current = inc;` at the top level followed by `current(10)` failed at link time with an undefined `calynda_unit_current`, whichever way the variable was declared. The call now goes through the variable's value, so it follows later assignments.
- A lambda may be the body of a lambda (`(int32 n) -> (int32 x) -> x + n`), the value in an assignment (`handler = (int32 x) -> x + 1;`) and the last branch of `? :`.
- **`cleanup(pointer, free)` works**, in `manual`, `manual checked` and `boot` code. It calls `free` directly, so no lambda is needed.
- `cleanup(pointer, release)` with a top-level function `release` links. It used to fail with an undefined `__calynda_pkg_release`.
- **A package from an `--archive` dependency can be used through its name.** After `import com.example.utils;`, `utils.twice(21)` works, as does `import com.example.utils as u;` and `u.twice(21)`; both were unresolved identifiers. Naming a member the package does not export, or using the package itself as a value, is an error that says so.
- An `import` of a module that no archive provides is reported at the import's own line when compiling with `--archive`; the position used to be missing.
- **Float-to-integer conversion gives the same result on every target.** The value is truncated toward zero; one beyond the integer type's range becomes the nearest 64-bit limit before it is narrowed, and NaN becomes 0. x86-64 used to give the minimum integer for all of those, and RISC-V the maximum for NaN.
- **`INT64_MIN / -1` and `INT64_MIN % -1` no longer stop the program on x86-64** (SIGFPE). They wrap like every other overflow, to `INT64_MIN` and 0, as they already did on AArch64 and RISC-V.
- **`manual checked` reads and writes the element's size.** A checked `deref` or `store` through `ptr<int8>`, `ptr<int16>`, `ptr<int32>` or `ptr<float32>` used to access 8 bytes whatever the element type was, overwriting neighbouring elements; and an access was checked only at its first byte. An access that runs past the end of its allocation now stops with `out-of-bounds access of N byte(s)`.
- `realloc` accepts a `ptr<T>` and returns the same pointer type.
- A function value prints as `<function>`. `stdlib.print(inc)` used to print a number taken from the function's address.
- The compiler builds with GCC 14 (a missing `<stdlib.h>` include).
- The release archive now contains the runtime archives, so an installed compiler can link programs.
- AArch64 and RISC-V runtime archives now include threads, non-local return, and `arr<?>` formatting.

## Changed

- Executables are much smaller: an empty program went from 89.7 KB to 14.6 KB and hello world from 89.8 KB to 18.9 KB. The runtime is built with `-Os` and per-function sections, and programs link with `--gc-sections` and are stripped. Pass `--debug` to keep symbols. Boot images are linked unchanged.
- The `calynda` binary went from 2.66 MB to about 0.5 MB (`-O2`, no debug info, stripped). Build with `make DEBUG=1` for a debuggable compiler.
- When code generation fails, the message says which operand or instruction could not be encoded instead of only "failed to render native assembly".
- `calynda build` on a `boot` program reports each language feature the freestanding runtime lacks, by name, instead of a linker error.
- `calynda` and the `build_native` tool use one linker driver and the same default runtime (mark-sweep).
- Value types are defined once, in `compiler/src/surface/types.def`. The runtime's type tags, the compiler's primitive tables (names, widths, signedness) and the alias spellings are all generated from it; nine separate copies of the tag list and twelve of the primitive list are gone.
- Builtin functions, builtin types and memory operations are defined once, in `compiler/src/surface/builtins.def`, and read by the tokenizer, parser, symbol table, type checker and lowering.
- `make test` also runs end-to-end tests (`compiler/tests/e2e`): real programs are compiled, run, and checked for output, exit status, and size.
- **`calynda check [--json] <file|->`** reports a program's errors and warnings without building it. It runs the whole compiler as far as assembly text, so it finds everything `build` would. With `--json` the result has each diagnostic's stage, position and related location, and the program's top-level declarations with their types. `-` reads the program from standard input.
- **`calynda surface`** prints the language's keywords, types, aliases, builtins, memory operations, module members and targets as JSON. The MCP server and the VS Code grammar are generated from it.
- Keywords are defined once, in `compiler/src/surface/keywords.def`; `io.stdlib`'s members and `num` are in `builtins.def`. `compiler/calynda.ebnf` is checked against them by `make test`, and now covers `thread_local`, omitted initialisers, the swap statement, `x -> body`, `manual (...) -> { }`, bare and `|var` parameters, and members named like keywords.
- The version is defined once, in the `VERSION` file at the top of the repository. The compiler, both `package.json` files and the release workflow read it.
- **The MCP server asks the compiler.** Its own TypeScript parser and checker (1,900 lines that accepted programs the compiler rejects and rejected programs it accepts) are gone: `analyze_calynda_code` and `validate_calynda_types` run `calynda check --json`, so they report real type errors with positions. Keyword, type and builtin lists and the grammar resource are generated from the compiler, and every example the server hands out is compiled by its tests. The published package is 43 KB (31 files) instead of a `dist` with source maps and declarations. The server needs a `calynda` binary: `CALYNDA_BIN`, a sibling `compiler/build/calynda`, or one on `PATH`.
- The VS Code grammar's keyword, type and builtin lists are generated from `calynda surface`. `==`, `!=`, `<=`, `>=`, `<<` and `>>` are highlighted as one operator each (the first character used to be taken as `=`, `!` or `<`), and a memory operation's name is highlighted only where it is called.
- **The VS Code grammar covers the rest of the language.** Function types, `type` / `union` / `layout` names, union variants, layout fields, generic parameters, calls, member access and `ALL_CAPS` constants have their own scopes; a binding given a lambda is highlighted as a function and any other as a variable; `asm` bodies are highlighted as assembly instead of as Calynda. Several rules that never took effect were fixed: the first parameter of a list was coloured differently from the others, the union-name rule used a regular expression VS Code rejects, and `f(Shape)` was split into a type `Shap` and a parameter `e`. The editor also auto-indents blocks and continues `/* */` comments. `node scripts/test-grammar.mjs` tokenizes snippets with the grammar and checks their scopes.
- **The source tree is ordinary C again.** The 97 `*_pN.inc` fragments (files cut every 250 lines, often in the middle of a function) are back inside the files they were cut from, and the rule that produced them and `scripts/split_long_file.sh` are gone. The compiler binary is byte-for-byte the same size before and after.
- **`compiler/Makefile` went from 1,438 lines to 285.** Sources are discovered instead of listed in 320 hand-written rules; the compiler, the tools and all 21 test binaries link one `build/libcalynda.a`; `make calynda` also builds the runtime archives the compiler links programs against; cross runtimes are built in `build/<arch>/`.
- Shared code lives in `compiler/src/support/`: one growable array, one text builder, one file reader and one diagnostic type replace nine, two, six and ten copies.
- **Machine instructions are structured.** `compiler/src/backend/machine/machine_opcodes.def` lists every instruction the machine layer may produce, and each instruction carries its operands as typed values (`MachineOperand`: register, immediate, frame slot, global, block, call target and so on) read once when it is built. An unlisted mnemonic or a malformed operand is refused there. The three copies of the text-matching operand translator are one exhaustive switch, and each back end has an exhaustive switch over the opcodes, so an instruction or operand a back end does not handle is a compile error in the compiler rather than text the assembler rejects.
- The compiler and its tests build with no warnings under `-Wall -Wextra -pedantic` (GCC 14).
- Documentation was corrected against the compiler: commands and file formats that never existed (`calynda compile`, `calynda dump`, `car create`, a bytecode interpreter and binary format, a bundled standard library, `io.stdlib.readLine`) are gone, every complete program in the README and the bare-metal guide is checked with `calynda check`, and CI checks every relative link.

## Backward compatibility

These programs compiled before and are now rejected. Each one previously produced a wrong result or a crash.

- Names beginning with `__calynda_` cannot be declared; they are the runtime's. A declaration with such a name used to compile and then fail to link.
- **Unknown modules.** `import does.not.exist;` is an error. Imports must name `io.stdlib` or a package from an `--archive` dependency. `io.stdlib` provides `print` and `input` only.
- **`print` / `input` are direct calls.** They take at most one argument (use a template literal to combine values) and cannot be stored in a variable or passed as a value yet.
- **Implicit integer narrowing.** `int32 i = someInt64;` needs an explicit cast: `int32(someInt64)`. This includes `.length`, which is `int64`. Widening is still implicit, and constants are accepted wherever their value fits.
- **Out-of-range integer constants.** `int8 x = 300;` and `uint8 u = -1;` are errors. Integer literals have type `int32`, `int64`, or `uint64` depending on their size.
- **Memory operations outside `manual`.** `malloc`, `calloc`, `realloc`, `free`, `deref`, `store`, `offset`, `addr`, `cleanup`, and `stackalloc` are only allowed inside a `manual { ... }` block, as the grammar always said.
- **Arithmetic on untyped values.** `(var x) -> x + 1` is an error, as `==` on untyped values already was: write `int32(x) + 1`. The operation used to run on whatever bits the value happened to have.
- **`var` arguments are passed as values.** A plain value passed to a `var` parameter used to be wrapped in a hidden zero-argument function (so `x()` returned it and `x` itself was a closure). It is now the value, with its type. A function passed to a `var` parameter is still a function.
- **Alias type names are spellings only.** `int`, `long`, `byte`, `sbyte`, `short`, `uint`, `ulong`, `float` and `double` are still accepted, but they are the same types as `int32`, `int64`, `uint8`, `int8`, `int16`, `uint32`, `uint64`, `float32` and `float64` everywhere: `typeof` and diagnostics use the canonical names.
- **`isint`, `isfloat`, `isbool` and `isstring` are false for arrays.** `isint(values)` on an `int32[]` used to be true.
- **The runtime ABI changed.** `__calynda_rt_array_literal` takes the element type as a third argument and array objects are 8 bytes larger; compiled programs must be rebuilt and linked against the matching runtime archives.
- **`typeof` on an array ends in `[]`.** Code that compared `typeof(values)` with `"int32"` must compare with `"int32[]"`.
- **`num` is an integer type.** A function written against `num` is compiled once with integer instructions, so passing a float through it, or mixing `num` with a float, is an error.
- **`%` on floats** is an error; it used to be accepted by the checker for some spellings.
- **Assigning to a member** (`value.count = 5`) is a compile error. No value has assignable members; on an untyped value this used to compile and stop the program at run time.
- **`thread_local` has two rules.** The type must be a number, `bool` or `char`, and the initial value must be a literal, because every thread starts from that value and no code runs at thread start to compute one. `thread_local` is not available in `boot` programs.
- **`asm` functions in `calynda bytecode`.** Portable bytecode cannot carry machine code; the function body used to be dropped silently.
- **A variable declared with a function's return type holds the function.** `int32 held = inc;` is accepted, and `held` is an `(int32) -> int32`, not an `int32`: arithmetic on it, or putting it in an `int32[]`, is an error. To call the function instead, add the arguments.
- **Default arguments need the function's own name.** `withDefault(1)` fills in the default; a call through a variable, parameter or array element (`held(1)`) must give every argument, because the variable can hold any function of its type. Before, such a call used the defaults of whichever function the variable was first given, even after `held = other;`.
- **A top-level function cannot be assigned to or swapped.** `inc = dec;` compiled and did nothing, because calls to `inc` are bound to its code. Hold the function in a variable (`var current = inc;`) and change that. A local function declared with default arguments cannot be reassigned either, for the reason above.
- **Function types match exactly.** A function passed, assigned or returned must have the same parameter types and return type as the function type expected; `(int32) -> int64` is not accepted where `(int32) -> int32` is. An untyped (`var`) value cannot be assigned to a variable of function type.
- **Two functions cannot be compared with `==` or `!=`.** Naming a function makes a new function value each time, so `inc == inc` was `false`. A function value can be compared with `null`.
- **The checked-memory helpers take a size.** `__calynda_bc_deref(ptr, size)` and `__calynda_bc_store(ptr, value, size)`; programs must be rebuilt and linked against the matching runtime archives.
- **`analyze_calynda_code` (MCP) no longer returns `ast`.** It returns the compiler's `symbols`, `declarations` and diagnostics. Both MCP tools accept a `target` argument.

## Known limits

- The AArch64 and RISC-V back ends are checked by assembling the output of every end-to-end test; they are executed only when a cross toolchain and `qemu-user` are installed, which CI does.
- The end-to-end suite has no program that runs unsigned division, shifts and comparisons on AArch64 or RISC-V outside CI; locally those are assemble-checked.
- Function values are closures, which the freestanding runtime does not have: a `boot` program can declare and call functions, but cannot pass one as a value. The compiler says so.
- A lambda's parameter types are always written out. `apply((int32 x) -> x + 1, 2)` takes the lambda's return type from the parameter it is passed to, but `apply(x -> x + 1, 2)` gives an untyped lambda, which a typed function parameter does not accept.

---

# Calynda 1.0.0-alpha.8

May 24, 2026

## Highlights

- **Compiler warnings, advisories, and size-focused builds.** The type checker now tracks non-fatal warnings and opt-in performance advisories separately from hard errors, and the CLI surfaces them during `calynda asm`, `build`, `run`, and archive compilation with source spans. New flags `--no-performance-warnings`, `--performance-advisories`, and `--size-focus` let you suppress dynamic-dispatch warnings, opt into minor performance advisories, or bias lowering toward smaller, more predictable helper-backed paths.
- **Dynamic callable dispatch and template diagnostics.** Calls made through `var` or other `external`-typed callable values now emit a default performance warning because they route through runtime helper dispatch instead of direct calls. Template literals now emit opt-in advisories, with stronger wording in `boot`, inside `manual` blocks, or under `--size-focus`, where interpolation stays on the runtime-helper path.
- **Omitted array extents preserve static shapes farther into the pipeline.** Declarations such as `int32[] values = [1, 2, 3]`, declared lambda returns, and parameter default values now absorb statically provable extents instead of immediately erasing them. When an omitted extent still depends on runtime flow, the compiler remains permissive but can emit an advisory that the length stays runtime-derived.
- **Typed bindings can now omit initializers.** The parser now accepts `Type name;` for top-level and local bindings. Semantic acceptance is intentionally narrower: explicitly typed, non-`final` bindings get default initialization, while `var` and `final` bindings still require an initializer. HIR then synthesizes concrete defaults such as `0`, `false`, or `null`, so later IR and codegen do not need to carry uninitialized slots.
- **MIR and native assembly now prune unreachable initialization more aggressively.** MIR reachability analysis drops unreachable top-level callable units and pure dead `__mir$module_init` segments, including branching and short-circuit-only initialization that no reachable code reads. Native assembly emission now follows reachable roots as well, skipping dead machine units, dead static-array roots, and their startup-registration glue.
- **Hosted template lowering has a clearer fast path.** Ordinary hosted single-expression templates such as `` `${value}` `` keep the cheap cast-based path when possible, while strong contexts (`boot`, `manual`, or `--size-focus`) intentionally route through the generic template builder. This makes the cost model more explicit and gives size-sensitive builds a predictable lowering choice.
- **Diagnostics knowledge is now shared with tooling.** The compiler tree now carries a warning/advisory catalog, and the MCP server exposes the same families through `calynda://diagnostics`, the `explain_calynda_diagnostic` tool, and structured diagnostic details in analyzer and validator results.
- **Regression and benchmark coverage expanded.** New parser, type-checker, HIR, MIR, asm-emission, CLI, and MCP regressions cover the new diagnostics and pruning behavior, and a recursive Fibonacci benchmark now ships under `benchmarks/recursive-fib/` with Calynda, C, and Rust baselines.

## Backward compatibility

- `var name;` and `final T name;` remain invalid; only explicitly typed, non-`final` bindings can omit the initializer.
- Dynamic callable dispatch through `var` or `external` now warns by default but does not fail the build. Pass `--no-performance-warnings` to silence it.
- `--performance-advisories` is opt-in. Enabling it, especially with `--size-focus`, may surface new notes for template literals and runtime-derived omitted array extents.
- Unused pure top-level initializers may now disappear from MIR and assembly output if no reachable code reads them.

---

# Calynda 1.0.0-alpha.7

May 16, 2026

## Highlights

- **Typed MMIO and cache-control builtins.** `mmio<T>` now joins `ptr<T>` as a first-class low-level memory surface. `mmio<T>.value` type-checks as `T`, stays assignable through `offset(mmio, n).value`, supports compound assignment and postfix operators, and lowers through dedicated volatile helpers instead of the plain pointer path. The embedded/runtime surface also grows `fence()`, `cacheclean(address)`, and `cachefinal()` for ordering and cache maintenance.
- **Statement-level inline assembly.** Block bodies can now contain `asm { ... };` statements in addition to top-level `asm(...) -> { ... };` declarations. HIR lowers each statement by synthesizing a hidden zero-argument asm unit and then emitting an ordinary call, so the surface works in `boot` and hosted code without a separate execution model.
- **Sized-array semantic enforcement.** Declared extents in `T[2]`, `T[2][3]`, and similar forms are now preserved long enough for semantic analysis to reject mismatched initializer sizes, assignments, parameter defaults, lambda returns, call arguments/results, and ternary merges when shape metadata survives.
- **Static final global arrays lower as static objects.** Immutable module-scope arrays no longer have to be rebuilt at runtime during module initialization. Native lowering now materializes them as static objects directly, reducing startup work and making generated output more deterministic.
- **CLI/runtime GC controls.** `calynda build`, `calynda run`, and `calynda asm` now accept `--manual-bounds-check`, `--gc marksweep|legacy`, and `--gc-plugin path.a`. Hosted installs now ship both `calynda_runtime.a` and the default mark-and-sweep archive `calynda_runtime_ms.a`, while `boot` continues to link against `calynda_runtime_boot.a`.
- **Tooling and repository sync.** The compiler tree was split further into focused subdirectories to preserve the 250-line/15-entry rules, and the MCP server, release docs, and Calynda/Calynda QA agents are refreshed to cover the alpha.7 embedded, GC, and array-shape surface.

## Backward compatibility

- `mmio<T>` is additive; existing `ptr<T>` manual-memory programs keep their previous semantics.
- Sized-array checking is stricter where fixed extents were previously ignored, so programs with mismatched declared shapes may now fail during semantic analysis.
- The default hosted GC is now mark-and-sweep. Pass `--gc legacy` to preserve the previous append-only registry behavior.

---

# Calynda 1.0.0-alpha.6

May 4th, 2026

## Highlights

- **Untyped `var` parameters.** Functions and lambdas may now declare a parameter as `var name` (no type) — the parameter accepts a value of any type, opaque at compile time, and is inspected at run time using the existing type-query intrinsics (`typeof`, `isint`, `isstring`, `isarray`, …). `var` parameters cannot be varargs and cannot precede a typed parameter. The grammar (`compiler/calynda.ebnf`) gains a new `Parameter` alternative for the untyped form.
- **`|var` early-return parameters.** A lambda parameter may be prefixed with `|` to mark it as an early-return value: writing through such a parameter performs a non-local return out of the enclosing call. A new runtime helper layer (`runtime_nlr.c`, `__calynda_rt_nlr_push`/`_invoke`/`_check_pop`/`_get_value`) implements the unwinding using a thread-local slot stack.
- **`num` built-in generic numeric type.** `num` is a compile-time placeholder that resolves to whichever numeric primitive (`int8` … `int64`, `uint8` … `uint64`, `float32`, `float64`) the call site requires. A single overload written against `num` participates in numeric widening at each call site.
- **`arr<?>` wildcard array type.** `arr<?>` may be used as a parameter or storage type to accept any primitive-element array (`int32[]`, `string[]`, `float64[]`, …). The element type is opaque inside the body and accessed through indexing plus the runtime type queries.
- **Capture-by-reference lambdas.** Closures now observe writes to enclosing locals: a lambda that captures `x` and is called after `x = …` sees the updated value. Capture analysis (`mir_capture_analysis*`) was extended; previously every captured variable was a value-copy.
- **`car(s)` and `cdr(s)` accept `string`.** `car` returns the first byte as a `char`; `cdr` returns a new `string` with the first byte removed. Both abort at runtime on an empty string. Existing array overloads are unchanged.
- **User-input intrinsics.** New runtime functions wired into the compiler for reading from standard input (line-oriented and typed read variants). They are dispatched through the existing runtime ABI table; see `runtime/runtime.c` and `runtime/runtime_format.c` for details.
- **First release with a standard library.** A small `lib/` of `.cal` modules ships alongside the toolchain (`conditional.cal`, `loop.cal`, `math.cal`, `string_utils.cal`, plus a `structure/` package). Modules are imported through the existing `import` machinery and packaged via `.car`.
- **Expanded bare-metal support.** The runtime is now split into a hosted archive (`calynda_runtime.a`) and a freestanding boot archive (`calynda_runtime_boot.a`). The boot archive is compiled with `-ffreestanding -fno-builtin -fno-stack-protector` and is what `boot -> { ... };` programs link against. Cross-compiled aarch64 and riscv64 boot archives (`calynda_runtime_boot_aarch64.a`, `calynda_runtime_boot_riscv64.a`) are produced by `make runtime-aarch64` / `make runtime-riscv64`. `install.sh` now installs both archives.
- **Improved type-checker / lambda subsystem.** `type_checker_lambda.c`, `type_checker_resolve_binding.c`, `type_checker_types.c`, and `type_checker_ops.c` were extended to integrate `var`, `num`, `arr<?>`, `|var`, and reference captures with overload resolution and operator dispatch.
- **MIR / HIR lowering updates.** `hir_lower_expr*`, `mir_lower*`, `mir_expr_call.c`, `mir_lambda.c`, `mir_lvalue.c`, `mir_store.c`, `mir_capture*`, and `mir_tco.c` were touched to lower the new parameter forms, capture-by-reference, and non-local returns.
- **CLI/build updates.** `cli/build_native*`, `cli/calynda_compile.c`, `cli/calynda_commands.c`, `cli/calynda_car.c`, `cli/calynda_utils.c` updated for the boot-runtime split and improved CAR archive handling.
- **Repository policy.** Top-level entries per directory are kept ≤ 15 and every C source/header file is now ≤ 250 lines. `compiler/src/parser/` was split (`util/` subdirectory holds `parser_lookahead.c`, `parser_utils.c`) and `compiler/tests/ir/` was split into `bytecode/`, `hir/`, `lir/`, `mir/` subdirectories. Files that exceeded the 250-line target were broken up via the `scripts/split_long_file.sh` helper, which cuts a long file at safe boundaries (blank lines, closing braces, struct-entry endings) and chains the parts together with `#include` fragments (`*_p2.inc`, `*_p3.inc`, … for `.c` files; `*_hp2.inc`, `*_hp3.inc`, … for headers, to avoid name collisions). The original symbol of each split file remains a single translation unit; only the textual layout changed.
- **MCP server + agent.** `mcp-server/` knowledge files (`grammar-structure`, `grammar-expressions`, `examples-v3`), parser modules (`lexer-defs`, `parser-blocks`, `parser-declarations`, `parser-statements`), and prompt/tool surfaces were updated to expose `var`, `num`, `arr<?>`, `|var`, capture-by-reference, and the new `car`/`cdr` overloads. The `calynda` agent definition was refreshed accordingly.

## Removed

- `.github/prompts/plan-alpha5AgentFleet.prompt.md` (alpha.5 planning artifact, no longer relevant).

## Backward compatibility

- All grammar additions are opt-in; existing `.cal` programs continue to parse and type-check.
- Programs that do not use `boot` link only against `calynda_runtime.a` as before; the boot archive is consumed only by `boot -> { ... };` programs.

# Calynda 1.0.0-alpha.5

April 17, 2026

## Highlights

- **`start` is now argument-optional and return-optional.** The entry point no longer requires `(string[] args)` parameters or an `int32` return. All four forms are now valid: `start -> expr;`, `start -> { ... };`, `start(string[] args) -> expr;`, and `start(string[] args) -> { ... };`. A void `start` body that falls through or uses bare `return;` exits with code 0.
- **`boot` no longer takes arguments or parentheses.** The bare-metal entry point is now written as `boot -> { ... };` instead of `boot() -> { ... };`, reflecting that it bypasses the runtime entirely and therefore cannot receive any parameters.
- **Operator overloading.** Top-level bindings may now share the same name with different parameter types. The type checker selects the correct overload at each call site using exact-type matching first, then numeric widening. Ambiguous call sites (where two overloads match equally well) are diagnosed as errors.
- **Default parameter values.** Parameters may now carry a default expression: `Type name = expr`. Callers may omit trailing defaulted arguments; the HIR inlining pass substitutes the default expression at each omitted call site. A default expression may only reference parameters declared earlier in the same list.
- **Swap operator (`><`).** `x >< y;` atomically exchanges the values of two writable expressions. The HIR expansion pass lowers the swap into a standard read/modify/write triple so no new runtime helpers are needed.
- **Self tail-recursion elimination.** The MIR pass now detects when the sole recursive call in a lambda is in tail position and rewrites the unit into an explicit loop, preventing stack growth for deeply recursive programs.
- **Type-query builtins.** Four new intrinsics are available anywhere in Calynda code: `typeof(value)` returns a `string` naming the runtime type; `isint(value)`, `isfloat(value)`, `isbool(value)`, `isstring(value)`, and `isarray(value)` return `bool`; and `issametype(x, y)` returns `bool`. These are dispatched through the runtime rather than resolved as compile-time constants.
- **Wildcard imports fixed.** `import pkg.*;` now correctly injects all exported symbols from `pkg` into the current scope. Previously wildcard imports parsed but symbols were not merged, causing unresolved-identifier errors on direct calls like `print("…")`.
- **External `.car` dependency archives.** `calynda build`, `run`, and `asm` now accept `--archive path.car` (repeatable) and `--archive-path dir` (loads all `.car` files from a directory) to resolve imports against prepackaged library archives without repacking the application source.
- **Version string corrected.** `calynda --version` now reports the correct `1.0.0-alpha.5` string. Previously all releases reported `1.0.0-alpha.2`.

---

# Calynda 1.0.0-alpha.4

April 17, 2026

## Highlights

- Top-level lambda-style bindings can now call themselves recursively. Previously, any reference to a binding name from within its own lambda initializer was rejected with "Circular definition involving 'X'". The type checker now seeds the callable signature before checking the lambda body, so recursive self-calls observe the correct type without triggering the circular-definition guard. Non-lambda initializers still reject genuine cycles.

---

# Calynda 1.0.0-alpha.3

April 16, 2026

## Highlights

- `calynda asm` now accepts `.car` archives in addition to `.cal` source files. `calynda build` and `calynda run` already supported archives; `asm` now matches that behavior so multi-file projects can inspect generated assembly without an intermediate step.
- `manual(args) -> { ... }` is a new whole-function manual shorthand. It is syntactic sugar for a lambda whose entire body is wrapped in a `manual { ... }` block. The existing `manual { ... };` statement form is unchanged.
- `car(arr)` and `cdr(arr)` are new built-in functions for arrays. `car` returns the first element of a non-empty array; `cdr` returns a new array containing every element except the first. Both abort at runtime on an empty array.
- String indexing is now supported. `str[i]` returns the `char` byte at position `i`. Out-of-bounds access aborts at runtime. The index expression must be integral.
- Returns inside `manual { ... }` sub-blocks now correctly propagate into the enclosing lambda or `start` return analysis. Previously, a `return` nested inside a manual block was not counted toward the whole-function return obligation, causing spurious type errors.

---

# Calynda 1.0.0-alpha.2

April 16, 2026

## Highlights

- The CLI now exposes version metadata via `calynda --version`.
- The strict race-checker flag is frozen as `--strict-race-check`.
- `spawn` now selects its result type by callable return: zero-argument `void` callables return `Thread`, and zero-argument non-`void` callables return `Future<T>`.
- The shipped alpha.2 member surface is `Thread.join()` / `Thread.cancel()`, `Future<T>.get()` / `Future<T>.cancel()`, and `Atomic<T>.new(value)` / `.load()` / `.store(value)` / `.exchange(value)`.
- `thread_local` storage exists for cross-thread identity, but it is not a general stack-local mechanism.
- `Atomic<T>` is currently limited to first-class single-word runtime values.
- `boot()` remains a freestanding entry contract; the RISC-V `_start` path no longer advertises Linux-only exit behavior.

## Concurrency Notes

- Cancellation uses pthread cancellation semantics.
- Forced cancellation does **not** yet guarantee Calynda-level cleanup execution for `manual { ... };` or `manual checked { ... };` scopes.
- Alpha.2 documentation, bytecode notes, roadmap closeout text, and MCP/help surfaces are now aligned to the landed concurrency contract.

---

# Calynda 0.4.0

April 16, 2026

## Highlights

- Shared runtime descriptor metadata is now frozen across heterogeneous arrays, tagged unions, bytecode constants, and native lowering.
- `arr<?>` now has explicit 0.4.0 semantics: shape-locked literal construction, indexed reads as `<external>`, indexed writes rejected, and identity-based array equality.
- Tagged unions now expose read-only `.tag` and `.payload` access as first-class language operations with dedicated MIR, LIR, bytecode, and native helper lowering.
- `manual { ... };`, `manual checked { ... };`, and `ptr<T>` are now the stable unsafe manual-memory surface for 0.4.0.
- `stackalloc(size)` is defined as manual-scope scratch storage reclaimed at scope exit, and `manual checked` now uses a growable bounds registry instead of the old provisional fixed-cap table.
- Layout declarations remain intentionally limited to scalar primitive fields in 0.4.0.

## Tooling And Docs

- The README, MCP server metadata, and VS Code syntax extension are synced to the 0.4.0 language surface.
- The CLI help and installation docs now describe the shipped runtime archive and the `pack` workflow for CAR archives.

---

# Calynda 0.3.0

April 15, 2026

## New Features

### ARM64 support

Linux AArch64 is now a supported compilation target. Pass `--target aarch64-linux`
to `calynda build` to produce AArch64 assembly. The default target remains Linux
x86-64 SysV.

### Inline assembly declarations (`asm()`)

A new top-level declaration form lets you write platform-specific routines directly
in a Calynda source file:

```
int32 my_add = asm(int32 a, int32 b) -> {
    mov eax, edi
    add eax, esi
    ret
};
```

The assembly body is passed through to the assembler unchanged. Parameters follow
normal Calynda type syntax and map to ABI registers. The `export` and `static`
modifiers are supported.

### Bare-metal entry point (`boot()`)

`boot()` is an alternative entry point that bypasses the Calynda runtime entirely
and emits a raw `_start` symbol. It is intended for freestanding and embedded
targets where no OS runtime is available.

```
boot() -> 0;
```

`boot()` and `start()` cannot coexist in the same compilation unit.

### CAR source archives

The CAR (Calynda Archive) format bundles multiple `.cal` source files into a single
portable archive. Two new CLI subcommands are available:

- `calynda car create archive.car src/` — creates an archive from a directory.
- `calynda car extract archive.car` — extracts files from an archive.

### RISC-V 64 support

Linux RISC-V 64 (RV64GC) is now a supported compilation target. Pass
`--target riscv64-linux` to `calynda build` to produce RISC-V assembly.

### Manual memory boundary (`manual { ... };`) *(experimental in 0.3.x; stable in 0.4.0)*

`manual { ... };` opens an unsafe scope for direct memory management.
`manual checked { ... };` routes those operations through bounds-checked runtime
helpers. The following built-in expressions are available inside a manual block:

| Expression | Returns | Description |
|---|---|---|
| `malloc(size)` | `int64` | Allocates `size` bytes. |
| `calloc(count, size)` | `int64` | Allocates zeroed memory. |
| `realloc(addr, size)` | `int64` | Resizes an allocation. |
| `free(addr)` | `void` | Releases an allocation. |
| `stackalloc(size)` | `int64` | Allocates manual scratch space and auto-registers a deferred free. |
| `deref(addr)` | element type | Reads the value at `addr`. |
| `store(addr, value)` | `void` | Writes `value` to `addr`. |
| `offset(addr, count)` | `int64` | Advances `addr` by `count` elements. |
| `addr(expr)` | `int64` | Takes the address of a value. |
| `cleanup(value, fn)` | same as `value` | Registers `fn(value)` for manual-scope exit. |

`cleanup()` callbacks also run before a `return` or `throw` leaves an enclosing
manual block.

This surface shipped experimentally in 0.3.x. For 0.4.0, the contract is now
frozen: `manual { ... };`, `manual checked { ... };`, and `ptr<T>` are stable
unsafe features, `stackalloc(size)` provides scope-local scratch storage
reclaimed on manual-scope exit rather than guaranteed machine-stack residency,
and `manual checked` uses growable runtime bounds tracking instead of a fixed
live-pointer ceiling.

### Typed pointers (`ptr<T>`) *(experimental in 0.3.x; stable in 0.4.0)*

Variables inside a `manual` block can be declared with `ptr<T>` to get typed
pointer semantics. When a `ptr<T>` variable is used with `deref`, `store`, or
`offset`, the compiler automatically sizes memory operations to `sizeof(T)`.

```cal
manual {
    ptr<int32> p = malloc(40);
    store(p, 7);
    int32 v = deref(p);
    ptr<int32> q = offset(p, 2);
    free(p);
};
```

All arguments must be integral types. The return value of `malloc`, `calloc`, and
`realloc` is a raw `int64` address with no type safety — use with care.

For 0.4.0, this pointer surface is considered stable, but it remains explicitly
unsafe: the raw address representation is unchanged, and the compiler only adds
typed sizing for `deref`, `store`, and `offset`.

## Small Changes

- Codebase refactor

---

# Calynda 0.2.1

April 4, 2026

Calynda 0.2.1 is a refactoring and cleanup release. No new language features are
introduced.

## Highlights

- The obsolete V1 grammar has been removed. The canonical grammar now lives at
  `compiler/calynda.ebnf` and reflects the full V2 language surface.
- `manual()` and `asm()` references have been removed from the grammar. Both are
  deferred to V3 and will not ship until their full design cycle is complete.
- Every compiler source file in `compiler/src/` has been refactored to stay under
  250 lines by splitting large modules into focused compilation units organized
  by logical concern (e.g., `parser_expr.c`, `parser_decl.c`).
- The Makefile has been updated to build all new split files.

## Grammar Cleanup

- Deleted the obsolete V1 grammar (`compiler/calynda.ebnf`).
- Removed `ManualStatement`, `ManualBody`, `MallocStatement`, `CallocStatement`,
  `ReallocStatement`, `FreeStatement`, and pointer operators `*`/`&` from the
  grammar — all deferred to V3.
- Renamed `compiler/calynda_v2.ebnf` to `compiler/calynda.ebnf` as the sole
  canonical grammar.

## Refactoring

- Split 26 source files that exceeded 250 lines into ~65 focused compilation
  units. Each split follows the module's existing header and public API — no
  external interface changes.
- All 1147 tests continue to pass.

---

# Calynda 0.2.0

April 4, 2026

Calynda 0.2.0 lands the V2 language surface on top of the 0.1.0 compiled
toolchain.

## Highlights

- Reified generics with Java-style `<T>`, `<K, V>`, and wildcard `<?>` syntax.
- Heterogeneous arrays via `arr<?>`, replacing the old struct concept.
- Tagged unions with `union Name<T> { Variant(T), Empty }` declarations.
- Expanded import model: module aliases (`as`), wildcard imports (`.*`),
  selective imports (`{a, b, c}`), and explicit `export` control.
- Primitive aliases: `byte`, `sbyte`, `short`, `int`, `long`, `ulong`, `uint`,
  `float`, `double` alongside Calynda-native type names.
- Prefix and postfix `++`/`--` operators.
- Varargs parameters (`Type... name`).
- Discard expression (`_`).
- `internal` modifier for nested helper visibility.
- `static` and `export` modifiers for top-level declarations.

## Deferred To V3

- `manual()` — manual memory boundary with malloc/calloc/realloc/free.
- `asm()` — inline assembly. Depends on `manual()` landing first.
- One-statement callback shorthand — pending explicit auto-lift rule decision.

---

# Calynda 0.1.0

April 2, 2026

This is the first public edition of Calynda.

Calynda 0.1.0 ships the first end-to-end compiled toolchain for the language: parsing, semantic analysis, lowering through multiple IR stages, native code generation for Linux x86_64, a portable bytecode emitter, a runtime layer for dynamic language features, and a command-line compiler that can build and run `.cal` programs.

## Highlights

- Native compilation now works end to end on Linux x86_64 SysV ELF. `calynda build program.cal` emits native assembly, links it with the runtime, and produces a runnable executable.
- The CLI also supports `calynda run`, `calynda asm`, and `calynda bytecode`, so the first edition is usable both as a compiler and as an inspection tool.
- A portable backend now exists alongside the native backend. Calynda can emit `portable-v1` bytecode from MIR as a compiled backend target.
- The repository now includes `install.sh`, which builds Calynda and installs the CLI together with the required `runtime.o` payload for new users.

## Language And Compiler Surface

This first edition includes the front-end and semantic pipeline needed to compile non-trivial Calynda programs.

- Recursive-descent parsing from the Calynda grammar in [calynda.ebnf](compiler/calynda.ebnf).
- Source-aware diagnostics for parse, symbol, and type errors.
- A required single `start(string[] args)` program entry point.
- Lambda-based callable model with first-class lambdas and closure lowering.
- Arrays, casts, member access, index access, function calls, assignments, ternaries, template literals, and `throw`.
- Multiple lowering stages: AST, HIR, MIR, LIR, codegen planning, machine emission, native assembly, and portable bytecode.

## Runtime And Backend Model

Calynda 0.1.0 is a compiled language release, not an interpreter release.

- Primary backend: native x86_64 SysV ELF.
- Secondary backend: `portable-v1` bytecode emission.
- Rejected path: interpreting AST, HIR, MIR, or later IR directly.

The runtime currently provides the helper surface needed for closures, callable dispatch, array literals and indexing, template construction, member access, dynamic casts, indexed and member stores, and thrown values. Native startup also boxes CLI arguments into Calynda `string[]` values before entering `start`.

## Tooling

- CLI binary: `build/calynda`.
- Install script: [install.sh](compiler/install.sh).
- VS Code syntax support is included in [vscode-calynda/README.md](vscode-calynda/README.md) and packaged locally as `calynda-syntax-0.1.0.vsix`.

## Installation

For a local user install:

```sh
sh ./install.sh
```

For a custom prefix:

```sh
sh ./install.sh --prefix /usr/local
```

The installer places the launcher in `bin/` and the real CLI plus `runtime.o` under `lib/calynda/` so the compiler can link generated executables correctly.

## Known Limits In 0.1.0

- Native compilation currently targets Linux x86_64 SysV ELF and uses `gcc` for final linking.
- The bytecode backend currently emits the `portable-v1` program form; this release does not yet ship a bytecode executor.
- Runtime-backed language features are present, but the runtime surface is intentionally narrow and focused on the helpers the compiler already lowers to.
- The bundled editor tooling is syntax highlighting and language configuration, not a full language server.

## First Edition Summary

Calynda 0.1.0 establishes the project's core direction: a compiled functional systems language with a real native backend, a defined runtime boundary, and a second compiled backend path for portability. This release is the foundation release for future work on backend depth, runtime capabilities, and broader tooling.
