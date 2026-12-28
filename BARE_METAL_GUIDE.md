# Bare Metal Guide

This is a guide I made to help you write code in Bare Metal.

## What is supported in Bare Metal

This guide describes the current `boot` surface as the compiler actually
implements it today.

`calynda check program.cal` and `calynda build program.cal` both report every
feature a `boot` program uses that the freestanding runtime does not provide,
by name. Use `check` to find out whether a program fits before building it.

The most important rule is this:

- `boot` is a freestanding entry point.
- It does not use the hosted `start(string[] args)` runtime startup path.
- `boot` links against a small freestanding sequence runtime for homogeneous
	arrays and strings.
- Features outside that freestanding helper subset are still not bare-metal-safe
	by default unless your environment provides the needed symbols too.

## Entry Point Rules

You can do these things:

- Declare exactly one bare-metal entry point with `boot -> expr;` or
	`boot -> { ... };`.
- Return an `int32`-like halt code from `boot`. The generated `_start` calls
	the `boot` body and then makes the Linux `exit` system call with that value,
	so on hardware without that system call `boot` should not return.

You cannot do these things:

- Give `boot` parameters.
- Declare both `boot` and `start` in the same compilation unit.
- Declare more than one `boot`.

## Definitely Supported

These features are part of the conservative bare-metal-safe subset and do not
depend on the hosted Calynda process runtime:

- Primitive scalar values such as integers, floats, booleans, and chars.
- Scalar unary and binary operations. Integers keep their declared width and
	wrap, as in hosted programs.
- Scalar casts.
- Top-level bindings (but not `thread_local` ones).
- Local variables and direct assignment to locals.
- Direct control flow such as `return`, branching, and loops encoded through
	normal expressions/statements.
- Direct calls to named top-level functions, including ones with variadic
	parameters.
- Explicit recursion when it stays on that direct top-level call path.
- Inline assembly declarations plus statement-level `asm { ... };` blocks.
- Typed MMIO handles via `mmio<T>` and `mmio<T>.value`.
- Cache-maintenance and ordering builtins `fence()`, `cacheclean(address)`, and `cachefinal()`.
- Bare-metal `_start` emission for `boot` programs.

`boot` also has built-in freestanding sequence support for these homogeneous
array and string operations:

- Array literals such as `[1, 2, 3]`.
- Array `.length`.
- Array indexing such as `values[i]`.
- Array index stores such as `values[i] = next`.
- `car(array)` and `cdr(array)`.
- String `.length`.
- String indexing such as `text[i]`.
- `car(string)` and `cdr(string)`.
- String comparison with `==` and `!=`.

Integer division or modulo by zero stops a `boot` program with a trap. There is
no console, so no message is printed.

In practice, if your code compiles down to normal arithmetic, local state,
direct global calls, explicit MMIO or inline assembly, and this small sequence
helper subset, it is a good bare-metal candidate.

## Freestanding Sequence Runtime

The compiler ships a dedicated boot runtime archive:

- `calynda_runtime_boot.a`

That archive provides the helper surface needed for homogeneous arrays and
strings in `boot` code without depending on hosted process startup.

Important limits:

- It is intentionally small and only covers the sequence subset listed above.
- It uses a fixed freestanding arena for array literals and `cdr(...)` results.
- Strings still use Calynda string objects internally, but in bare metal they
	behave like read-only `char` sequences for indexing, `.length`, `car`, and
	`cdr`.
- If you link your own freestanding object set instead of using
	`calynda_runtime_boot.a`, you must provide compatible definitions for the same
	helper symbols.

## `io.stdlib.print` In Boot Code

The compiler lowers `stdlib.print()` and `stdlib.print(value)` to direct calls
to `__calynda_rt_stdlib_print0` and `__calynda_rt_stdlib_print1` (and
`stdlib.input` to `__calynda_rt_stdlib_input0` / `input1`). In boot code the
argument is passed through unchanged.

The freestanding runtime shipped with the compiler has no console, so it does
**not** define these symbols:

- `calynda build` and `calynda check` on a boot program that calls
	`stdlib.print` or `stdlib.input` stop with an error that says so.
- To print from bare-metal code, emit assembly with `calynda asm` and link it
	against a runtime of your own that defines the helpers for your device (a
	UART, a framebuffer, semihosting).

The same applies to every other feature listed under "Not Bare-Metal-Safe By
Default" below: `calynda build` and `calynda check` name the feature and the
missing symbol instead of leaving you with a linker error.

## Rejected By The Compiler

These are rejected as part of the current freestanding `boot` contract:

- Unknown imported member calls such as `stdlib.missing()`.
- Imported member calls other than `io.stdlib.print` and `io.stdlib.input`.
- `io.stdlib.print` with more than one argument.
- `thread_local` bindings, which need an operating system's threads.
- Declaring both `boot` and `start`, or more than one `boot`.

## Not Bare-Metal-Safe By Default

These features still lower through helper calls or hosted object machinery that
the freestanding sequence runtime does not cover.

Treat them as unsupported by default in `boot` code.

- Template literals and string concatenation with `+`.
- Member access other than `.length` and `mmio<T>.value`.
- Casts that convert at run time, for example to `string`.
- `throw`.
- Tagged unions and heterogeneous arrays (`arr<?>`).
- Closures, including lambdas that capture variables, and functions used as
	values.
- Calling through callable values instead of direct named functions.
- Type-query builtins such as `typeof`, `isint`, `isfloat`, `isbool`,
	`isstring`, `isarray`, and `issametype`.
- Threading and concurrency features such as `spawn`, `Thread`, `Future<T>`,
	`Mutex`, and `Atomic<T>`.
- Hosted runtime startup features such as `start(string[] args)` argument boxing
	and `calynda_rt_start_process`.

## Manual Memory Features

The memory operations are only allowed inside a `manual { ... }` block, in
`boot` programs as in hosted ones.

These work in `boot`. The freestanding runtime provides them, and they touch
only the addresses you give them:

- `addr(value)` to turn a number into a `ptr<T>`
- `deref(pointer)` and `store(pointer, value)`, with the width of `T`
- `offset(pointer, count)` on a `ptr<T>` or an `mmio<T>`, in steps of `T`
- `mmio<T>` and `.value` for device registers

These do not, because there is no heap and no bounds table without an
operating system:

- `malloc`, `calloc`, `realloc`, `free`
- `stackalloc` (it is backed by the heap) and `cleanup(...)`
- the checked forms: `manual checked { ... }` and `ptr<T, checked>`

`calynda check` and `calynda build` name each one a `boot` program uses.

## Practical Writing Rules

If you want your `boot` code to be reliably portable across bare-metal targets,
stick to this style:

- Use primitive scalars and direct function calls.
- Use homogeneous arrays and strings freely when you stay inside `.length`,
	indexing, and `car`/`cdr`.
- Use statement-level inline assembly or MMIO wrappers for hardware access.
- Use `fence()` for ordering and `cacheclean(address)` / `cachefinal()` when you need a minimal cache-maintenance surface.
- Keep state in locals, globals, or hardware registers.
- Avoid any feature that feels object-like, runtime-backed, boxed, dynamic, or
	reflection-like.

Good bare-metal examples:

- `boot -> 42;`
- `boot -> { return uart_status(); };`
- `boot -> { uart_putc(72); uart_putc(73); return 0; };`
- `boot -> { mmio<uint32> uart = 0x4000_0000; uart.value = 72; fence(); return 0; };`
- `boot -> { manual { ptr<uint32> word = addr(0x2000_0000); store(word, 1); return int32(deref(word)); }; return 0; };`
- `boot -> { int32[] values = [1, 2, 3]; return car(values) + cdr(values)[0]; };`
- `boot -> { string text = "hello"; return int32(car(text)) + int32(cdr(text).length); };`
- direct calls into `asm()` functions, statement-level `asm { ... };`, or hardware wrapper functions

Bad default bare-metal examples:

- `boot -> stdlib.print(text.length);`
- template literals such as ``hello ${value}``
- `boot -> object.member;`
- `boot -> typeof(value);`
- `boot -> spawn worker;`
- `boot -> { manual { ptr<int32> p = malloc(64); }; return 0; };`

## Conservative Rule Of Thumb

If the feature stays within primitive code, direct calls, inline assembly, MMIO,
and the built-in homogeneous array/string sequence subset, it is a good bare-metal
fit.

If it needs helper support beyond `.length`, indexing, array literals, or
`car`/`cdr` on homogeneous arrays and strings, assume it is not safe in
bare-metal `boot` unless you have explicitly implemented that extra runtime
surface.
