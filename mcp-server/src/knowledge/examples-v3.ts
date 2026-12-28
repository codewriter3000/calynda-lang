import type { Example } from './examples';

export const EXAMPLES_V3: Example[] = [
  {
    name: 'inline-asm',
    description: 'Inline assembly declaration with platform-specific code',
    tags: ['asm', 'v3', 'backend'],
    code: `// The body is passed to the assembler unchanged, so it is target-specific.
// This one is x86-64: arguments arrive in edi and esi, the result leaves in eax.
int32 my_add = asm(int32 a, int32 b) -> {
    mov eax, edi
    add eax, esi
    ret
};

start -> my_add(2, 3);`,
  },
  {
    name: 'inline-asm-statement',
    description: 'Statement-level inline assembly inside a boot block',
    tags: ['asm', 'inline-asm', 'embedded', 'alpha-7'],
    code: `boot -> {
    asm {
        dsb sy
        isb
    };
    return 0;
};`,
  },
  {
    name: 'boot-entry',
    description: 'Freestanding bare-metal entry point that bypasses the Calynda runtime without promising Linux-only exit behavior',
    tags: ['boot', 'v3', 'embedded'],
    code: `boot -> 0;`,
  },
  {
    name: 'mmio-register',
    description: 'Typed MMIO register access with barriers and cache maintenance',
    tags: ['mmio', 'embedded', 'boot', 'alpha-7'],
    code: `boot -> {
    mmio<uint32> reg = 0x4000_0000;
    reg.value = 1;
    fence();
    cacheclean(reg);
    cachefinal();
    return 0;
};`,
  },
  {
    name: 'future-value',
    description: 'Non-void spawn returning a Future<T>',
    tags: ['future', 'spawn', 'alpha-2'],
    code: `start(string[] args) -> {
    Future<int32> job = spawn () -> 42;
    int32 value = job.get();
    return value;
};`,
  },
  {
    name: 'manual-memory',
    description: 'Manual memory management with malloc, free, and pointer operations',
    tags: ['manual', 'memory', 'v3'],
    code: `import io.stdlib;

start(string[] args) -> {
    manual checked {
        ptr<int32> scratch = malloc(8);
        // Runs when the manual block ends, on every path out of it.
        cleanup(scratch, (ptr<int32> p) -> { free(p); });
        store(scratch, 42);
        int32 value = deref(scratch);
        stdlib.print(value);
    };
    return 0;
};`,
  },
  {
    name: 'typed-pointer',
    description: 'Typed pointer with automatic element sizing via ptr<T>',
    tags: ['manual', 'memory', 'ptr', 'v3'],
    code: `start(string[] args) -> {
    manual {
        ptr<int32> p = malloc(40);
        store(p, 7);
        int32 v = deref(p);
        ptr<int32> q = offset(p, 2);
        free(p);
    };
    return 0;
};`,
  },
  {
    name: 'arm64-target',
    description: 'Compiling for AArch64 Linux target',
    tags: ['arm64', 'target', 'v3', 'backend'],
    code: `// Compile with: calynda build --target aarch64 main.cal
start -> 0;`,
  },
  {
    name: 'riscv64-target',
    description: 'Compiling for RISC-V 64 Linux target',
    tags: ['riscv64', 'target', 'v3', 'backend'],
    code: `// Compile with: calynda build --target riscv64 main.cal
start -> 0;`,
  },
  {
    name: 'car-archive',
    description: 'Working with CAR source archives',
    tags: ['car', 'archive', 'v3', 'cli'],
    language: 'sh',
    code: `# Pack a directory of .cal files into one archive
calynda pack src/ -o project.car
# Build, check or emit assembly from the archive
calynda build project.car -o build/project
calynda check project.car
calynda asm project.car`,
  },
  {
    name: 'manual-lambda-shorthand',
    description: 'Recursive explicitly typed top-level manual lambda binding',
    tags: ['manual', 'lambda', 'alpha-3', 'alpha-4', 'syntax', 'recursion', 'recursive', 'top-level-binding'],
    code: `int32 factorial = manual(int32 value) -> {
    return value <= 1 ? 1 : value * factorial(value - 1);
};

start(string[] args) -> {
    return factorial(5);
};`,
  },
  {
    name: 'layout-pointer',
    description: 'Primitive-field layout used with ptr<T> memory operations',
    tags: ['layout', 'ptr', 'manual', 'v4'],
    code: `layout Point { int32 x; int32 y; };

start(string[] args) -> {
    manual {
        ptr<Point> points = stackalloc(16);
        ptr<Point> next = offset(points, 1);
        _ = next;
    };
    return 0;
};`,
  },
  {
    name: 'swap-statement',
    description: 'Swap two assignable l-values of the same type with the >< operator',
    tags: ['swap', 'statement', 'v5'],
    code: `start(string[] args) -> {
    int32[] values = [1, 2, 3];
    values[0] >< values[2];
    return values[0];
};`,
  },
  {
    name: 'bare-start',
    description: 'Entry point with no parameters (bare start form)',
    tags: ['start', 'basic', 'v5'],
    code: `start -> {
    return 0;
};`,
  },
  {
    name: 'default-parameter',
    description: 'Lambda with a parameter that has a default value',
    tags: ['lambda', 'default', 'parameter', 'v5'],
    code: `int32 add = (int32 left, int32 right = left + 1) -> left + right;

start(string[] args) -> {
    return add(3);
};`,
  },
  {
    name: 'sized-array',
    description: 'Fixed-size array declarations with extent-aware semantic checks',
    tags: ['array', 'sized-array', 'alpha-7'],
    code: `int32 sum4 = (int32[4] values) -> values[0] + values[1] + values[2] + values[3];

start -> {
    int32[4] values = [1, 2, 3, 4];
    return sum4(values);
};`,
  },
  {
    name: 'gc-flags',
    description: 'Selecting the hosted GC backend from the CLI',
    tags: ['gc', 'cli', 'alpha-7'],
    language: 'sh',
    code: `# Default hosted runtime (mark-sweep collector)
calynda build main.cal
# Append-only runtime that never collects
calynda build --gc legacy main.cal
# Your own collector archive
calynda build --gc-plugin libcustom_gc.a main.cal`,
  },
];
