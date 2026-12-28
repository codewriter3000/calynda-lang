import { TYPE_DOCS } from '../knowledge/types';
import { EXAMPLES } from '../knowledge/examples';
import {
  PIPELINE_STAGES, NATIVE_PIPELINE, BYTECODE_PIPELINE,
  BACKEND_STRATEGY, SOURCE_TREE, ERROR_PATTERN, BUILD_TARGETS,
} from '../knowledge/architecture';
import { BYTECODE_ISA } from '../knowledge/bytecode';
import { findDiagnosticDocs, formatDiagnosticDoc } from '../knowledge/diagnostics';

export interface ExplainInput {
  topic: string;
}

export interface ExplainResult {
  explanation: string;
  examples?: string[];
}

export function explainTopic(input: ExplainInput): ExplainResult {
  const topic = input.topic.toLowerCase().trim();

  if (topic.includes('warning') || topic.includes('advisory') || topic.includes('diagnostic')) {
    const diagnosticMatches = findDiagnosticDocs(topic);
    if (diagnosticMatches.length > 0) {
      return {
        explanation: diagnosticMatches.map(doc => formatDiagnosticDoc(doc)).join('\n\n---\n\n'),
      };
    }
  }

  // Type documentation
  if (TYPE_DOCS[topic]) {
    const info = TYPE_DOCS[topic];
    let explanation = `**${info.name}**: ${info.description}`;
    if (info.size) explanation += `\n- Size: ${info.size}`;
    if (info.range) explanation += `\n- Range: ${info.range}`;
    return { explanation, examples: info.examples };
  }

  // Compiler pipeline stages
  for (const stage of PIPELINE_STAGES) {
    if (topic.includes(stage.name.toLowerCase())) {
      let explanation = `**${stage.name}** (${stage.dir})\n\n${stage.description}`;
      if (stage.keyTypes.length > 0)
        explanation += `\n\n**Key types:** ${stage.keyTypes.join(', ')}`;
      if (stage.keyFunctions.length > 0)
        explanation += `\n\n**Key functions:** ${stage.keyFunctions.join(', ')}`;
      explanation += `\n\n**Files (${stage.files.length}):** ${stage.files.join(', ')}`;
      return { explanation };
    }
  }

  // Architecture / pipeline topics
  const architectureExplanations: Record<string, string> = {
    pipeline: `**Compiler Pipeline**\n\nNative path:\n  ${NATIVE_PIPELINE}\n\nBytecode path:\n  ${BYTECODE_PIPELINE}`,
    architecture: `**Compiler Architecture**\n\n${SOURCE_TREE}`,
    backend: BACKEND_STRATEGY,
    bytecode: BYTECODE_ISA,
    'source tree': SOURCE_TREE,
    'build': `**Build System**\n\nBuild command: \`${BUILD_TARGETS.buildCommand}\`\nTest runner: \`${BUILD_TARGETS.testRunner}\`\n\n**Main binaries:** ${BUILD_TARGETS.mainBinaries.map(b => `${b.name} — ${b.description}`).join('; ')}\n\n**Debug tools:** ${BUILD_TARGETS.debugTools.map(b => `${b.name} — ${b.description}`).join('; ')}\n\n**Test suites (${BUILD_TARGETS.testSuites.length}):** ${BUILD_TARGETS.testSuites.join(', ')}`,
    'error pattern': ERROR_PATTERN,
    native: `**Native Backend**\n\n${NATIVE_PIPELINE}\n\nTargets: x86_64 SysV ELF (default), AArch64 AAPCS64 ELF, and RISC-V 64 LP64D ELF. Use \`--target aarch64\` or \`--target riscv64\` for cross-target output. Register allocation uses TargetDescriptor for target-specific register sets and ABI conventions.`,
    target: `**Target Abstraction**\n\nThe TargetDescriptor abstraction threads target-specific ABI, register, and instruction details through codegen, machine, and asm_emit.\n\nSupported targets:\n- x86_64 (default): x86_64 SysV ELF — rax (return), rdi/rsi/rdx/rcx/r8/r9 (args), r15 (closure env)\n- aarch64: AArch64 AAPCS64 ELF\n- riscv64: RISC-V 64 LP64D ELF\n\nPass \`--target aarch64\` or \`--target riscv64\` to calynda asm/build/run for cross-target output.`,
    car: `**CAR Source Archives**\n\nThe CAR (Calynda Archive) format bundles multiple .cal source files into a single portable archive.\n\nCLI commands:\n- \`calynda pack src/ -o archive.car\` — create an archive from a directory\n- \`calynda asm project.car\` — emit assembly directly from an archive\n- \`calynda build project.car\` — build directly from an archive\n- \`calynda run project.car\` — build and run from an archive\n\nIntra-archive imports are stripped; external imports are preserved.`,
  };

  for (const [key, explanation] of Object.entries(architectureExplanations)) {
    if (topic.includes(key)) {
      return { explanation };
    }
  }

  // Language feature explanations
  const keywordExplanations: Record<string, string> = {
    lambda: 'Calynda uses lambdas for all functions. Syntax: `(type param) -> expr` or `(type param) -> { ... }`. Whole-function manual shorthand is also supported for block-bodied lambdas: `manual(type param) -> { ... }`. Explicitly typed top-level lambda bindings are recursive within their own body; this also applies to whole-function manual shorthand, but not to inferred, local, or non-lambda bindings. A lambda binding is declared with the type the lambda returns (`int32 inc = (int32 x) -> x + 1;`), and its own type is the function type `(int32) -> int32`. A lambda may be the body of a lambda: `(int32 n) -> (int32 x) -> x + n`. Closures capture outer locals/parameters by symbol identity.',
    'function type': 'A function type is written like a lambda without the parameter names: `(int32, int32) -> int32`. `var` stands for an untyped parameter and `Type...` for a trailing variadic one; `->` groups to the right. It can be the type of a parameter (`int32 apply = ((int32) -> int32 f, int32 x) -> f(x);`), of a variable holding an existing function (`(int32) -> int32 held = inc;`; `int32 held = inc;` and `var held = inc;` declare the same variable), of a return value, of an array element (`((int32) -> int32)[] table = [inc, dec];`) or of a `type` alias (`type IntOp = (int32) -> int32;`). Function types match exactly: the parameter types and the return type must be the same. A lambda written where a function type is expected takes its return type from it. Two function values cannot be compared with `==`; a function value can be compared with `null`. Default arguments are filled in only when a function is called by the name it was declared with; a call through a variable, parameter or array element gives every argument. A top-level function is not a variable and cannot be assigned to. `boot` programs cannot pass functions as values.',
    start: 'The `start` function is the program entry point. Syntax: `start(string[] args) -> { ... };` or the bare form `start -> { ... };` (no parameters). It implicitly returns int32 (the exit code). The compiler enforces exactly one `start`.',
    var: '`var` has two roles. As a binding type it infers the type: `var x = 42;` is an `int32`. As a parameter, `(var value) -> ...` (or just `value -> ...`) accepts a value of any type; the value knows its type at run time (`typeof`, `isint`, `isstring`, ...) and must be cast before arithmetic: `int32(value) + 1`.',
    throw: '`throw value;` is a statement that stops the program with an error (exit status 70 if nothing handles it). Because it is a statement, a conditional throw goes through a function: `int32 fail = (string why) -> { throw why; return 0; };` then `b == 0 ? fail("division by zero") : a / b`.',
    exit: '`exit;` is sugar for `return null;` in void-typed lambdas. HIR normalizes it into `return;`.',
    template: 'Template literals use backticks with ${} interpolation. Example: `\\`Hello ${name}\\``. Zero-argument callable interpolations are auto-called during MIR lowering.',
    array: 'Arrays use T[] syntax for homogeneous arrays and `arr<?>` for heterogeneous arrays. Example: `int32[] nums = [1, 2, 3];` or `arr<?> mixed = [1, true, "hello"];`. Heterogeneous arrays are shape-locked after literal construction; indexed reads produce external values that usually need explicit casts.',
    cast: 'Casts use function-call syntax with a type name: `int32(myFloat)`, `float64(myInt)`, `string(n)`, `bool(n)`. A cast to an integer type wraps to its width (`int8(300)` is 44) and drops a fraction. A string is parsed: `int32("12")`, `float64("2.75")`. An untyped (`var`) value must be cast before arithmetic.',
    mmio: '`mmio<T>` is the typed MMIO/device-memory surface. It behaves like a volatile address with a known element type: `offset(mmio, n)` uses typed strides, `.value` reads/writes as `T`, and cache helpers accept the handle as an address source.',
    ternary: 'Ternary expressions: `condition ? consequent : alternate`. MIR lowers them into explicit branch/join blocks with synthetic merge locals.',
    modifier: 'Modifiers: `export`, `public`, `private`, `final`, `static`, `internal`, `thread_local`. `internal` on a local binding restricts it to nested lambdas. `thread_local` gives a top-level binding a separate copy in every thread.',
    import: 'Import styles: `import io.stdlib;` (plain), `import io.stdlib as std;` (alias), `import io.stdlib.*;` (wildcard), `import io.stdlib.{print, input};` (selective). `io.stdlib` is the only module the compiler provides, and it has two members: `print(value)` and `input()` / `input(prompt)`. Any other module must come from an `--archive` dependency; importing a module that does not exist is an error.',
    package: 'Declare the package: `package myapp.utils;`.',
    return: '`return expr;` returns a value from a lambda. `return;` for void lambdas. The type checker enforces contextual return errors for non-void lambdas and start.',
    null: '`null` is the null value. void functions implicitly return null.',
    union: 'Tagged unions with optional generic parameters. Syntax: `union Option<T> { Some(T), None };`. Unions support variant construction (`Option.Some(42)`, `Option.None`) plus read-only `.tag` and `.payload` access on union values.',
    generic: 'Reified generics use `<T>` syntax. Named types, union declarations, `arr<?>`, `ptr<T>`, `Future<T>`, and `Atomic<T>` support type parameters. Wildcard `?` survives into the shared runtime descriptor model.',
    closure: 'A lambda captures the outer locals and parameters it uses, by reference. A top-level function is also a value: it can be stored (`(int32, int32) -> int32 f = add;` or `var f = add;`), passed to a parameter of its function type or to an untyped one, returned, or kept in an array. `typeof` of a function is `"function"`.',
    increment: 'Pre/post increment/decrement: `++x`, `x++`, `--x`, `x--`. The result wraps to the variable\'s width, so a `uint8` holding 255 becomes 0.',
    discard: 'The discard expression `_` can be used as an assignment target to explicitly ignore a value: `_ = computeSomething();`',
    varargs: 'A variadic parameter is written `Type... name` and must be last. Inside the function `name` is a `Type[]` holding every argument passed from that position on (possibly none): `int32 count = (int32... nums) -> int32(nums.length);`. Parameters may also have default values, `Type name = defaultExpr`, which must come after required parameters.',
    'default parameter': 'Parameters can carry default values using `= expression` after the name. Example: `(int32 left, int32 right = left + 1) -> left + right`. Default values must appear after non-default parameters.',
    swap: 'The swap statement `a >< b;` atomically exchanges the values of two assignable l-values of the same type in a single statement. Both targets must be mutable and non-final. HIR lowers a swap into a temp-local plus two assignment statements. Example: `values[0] >< values[2];`.',
    'sized array': 'Declared fixed-size arrays such as `int32[4]` and `int32[2][3]` are now checked semantically where extent metadata survives: binding initializers, assignments, call boundaries, parameter defaults, lambda returns, and ternary merges reject mismatched shapes.',
    internal: 'The `internal` modifier on local bindings restricts access to nested lambda scopes only; the type checker enforces visibility by walking scope boundaries.',
    'inline asm': 'Block bodies also accept statement-level inline assembly: `asm { ... };`. The compiler lowers each statement by synthesizing a hidden zero-argument asm unit and then calling it from the surrounding function or `boot` body.',
    asm: '`asm()` is the top-level inline assembly declaration form. Syntax: `int32 name = asm(int32 a, int32 b) -> { mov eax, edi; add eax, esi; ret };`. Block bodies also accept statement-level `asm { ... };` forms. Assembly text is passed through to the assembler unchanged, parameters follow normal Calynda type syntax, and the `export` / `static` modifiers are supported on declarations.',
    boot: '`boot` is a bare-metal entry point that bypasses the Calynda runtime and emits a freestanding `_start` symbol. Intended for freestanding and embedded targets. Syntax: `boot -> 0;` or `boot -> { ... };`. `boot` and `start` cannot coexist, and the contract does not advertise Linux-only exit behaviour for bare-metal entry glue.',
    manual: '`manual { ... };` and `manual checked { ... };` are the stable unsafe manual-memory surface. Whole-function manual shorthand is also supported for block-bodied lambdas: `manual(type param) -> { ... }`, which desugars to a normal lambda whose body is wrapped in an existing manual block. When that shorthand is used in an explicitly typed top-level binding, the binding is recursive within its own body. Built-ins include malloc/calloc/realloc/free, cleanup(value, fn) (or `cleanup(pointer, free)` to free the pointer when the block ends), stackalloc(size), deref, store, offset, and addr. All of them also work in `boot` programs, which have a fixed heap inside the image. `ptr<T>` adds typed sizing for deref/store/offset, `manual checked` routes through growable bounds tracking, and `stackalloc(size)` means manual-scope scratch storage reclaimed at scope exit. Forced pthread-style cancellation does not yet guarantee Calynda-level cleanup execution for manual scopes.',
    fence: '`fence()` is the zero-argument barrier builtin for freestanding/device code. It returns `void` and lowers to the dedicated runtime/helper hook for target-specific memory ordering.',
    cacheclean: '`cacheclean(address)` performs cache-line cleaning for an integral address, `ptr<T>`, or `mmio<T>` handle. It returns `void` and is intended for bare-metal / low-level runtime coordination.',
    cachefinal: '`cachefinal()` completes a cache-maintenance sequence and returns `void`.',
    recurs: 'Calynda supports recursion for explicitly typed top-level lambda bindings, including whole-function manual shorthand. This is a semantic rule rather than a distinct grammar production. Inferred, local, and non-lambda bindings do not gain recursive self-reference.',
    layout: '`layout Name { int32 x; int32 y; };` declares a struct-like type for use with `ptr<T>`, `offset`, `deref`, and `store`. Layout fields are limited to scalar primitive types.',
    spawn: '`spawn expr` runs a zero-argument callable on a new thread. If the callable returns `void`, the result is `Thread`; otherwise it is `Future<T>`. Members: `Thread.join()`, `Thread.cancel()`, `Future<T>.get()`, `Future<T>.cancel()`. Capturing a mutable variable in a spawned function is reported as a possible data race; use `final`, `thread_local` or `Atomic<T>`.',
    future: '`Future<T>` is produced by spawning a zero-argument non-void callable. Use `.get()` to join and read the result, or `.cancel()` for pthread-style forced cancellation.',
    atomic: '`Atomic<T>` is an atomically updated cell holding one value. Construct with `Atomic.new(value)` and use `.load()`, `.store(value)`, or `.exchange(value)`.',
    'thread_local': '`thread_local Type name = constant;` declares a top-level binding with a separate copy in every thread; each thread starts from the initial value. The type must be a number, `bool` or `char` (or an alias of one), and the initial value must be a literal. Not available in `boot` programs.',
    version: 'Use `calynda --version` to print the CLI version metadata.',
    'race check': '`--strict-race-check` turns the possible-data-race warning (a spawned function capturing a mutable variable) into an error.',
    gc: 'Hosted compilation now exposes `--gc marksweep|legacy` plus `--gc-plugin path.a`. The default hosted runtime archive is mark-and-sweep (`calynda_runtime_ms.a`); `--gc legacy` selects the older append-only registry, and `--gc-plugin` links a user-supplied archive that exports the GC backend interface.',
    'manual-bounds-check': 'The `--manual-bounds-check` CLI flag forces manual-memory operations through the checked helper path, even outside `manual checked { ... };` blocks.',
    'type alias': '`type Name = ExistingType;` creates a top-level type alias. Type aliases may carry normal declaration modifiers before `type`.',
    'numeric literal': 'Numeric literal separators use `_`. The tokenizer strips underscores before parsing, so forms like `1_000`, `0xFF_FF`, and `3.141_592` follow the existing literal grammar.',
    numeric: 'Numeric literal separators use `_`. The tokenizer strips underscores before parsing, so forms like `1_000`, `0xFF_FF`, and `3.141_592` follow the existing literal grammar.',
    arm64: 'ARM64 / AArch64 is a supported compilation target. Pass `--target aarch64` to `calynda asm`, `calynda build`, or `calynda run` to produce AArch64 output. The default target remains x86_64 SysV.',
  };

  for (const [key, explanation] of Object.entries(keywordExplanations)) {
    if (topic.includes(key)) {
      const relevantExamples = EXAMPLES
        .filter(e => e.tags.some(t => t.includes(key) || key.includes(t)))
        .map(e => e.code);
      return { explanation, examples: relevantExamples.slice(0, 2) };
    }
  }

  return {
    explanation: `No specific documentation found for "${input.topic}". Calynda is a compiled functional systems programming language with ~200 C source files across 12 directories.\n\nLanguage topics: types, thread, future, atomic, mutex, thread_local, spawn, recursion, type alias, numeric literals, lambdas, function types, manual shorthand, start, boot, unions, generics, closures, templates, arrays, sized arrays, mmio, cache builtins, casts, throw, exit, modifiers, imports.\n\nCompiler topics: pipeline, architecture, tokenizer, parser, AST, symbol table, type checker, HIR, MIR, LIR, codegen, machine, asm, bytecode, runtime, backend, build, source tree, error pattern, CAR archives.`,
  };
}
