export interface Example {
  name: string;
  description: string;
  code: string;
  tags: string[];
  /** 'cal' (the default) is a complete program that compiles; 'sh' is shell commands. */
  language?: 'cal' | 'sh';
}

import { EXAMPLES_V3 } from './examples-v3';

const BASE_EXAMPLES: Example[] = [
  {
    name: 'hello-world',
    description: 'Hello world program using template literals',
    tags: ['basic', 'template-literal', 'start', 'stdlib'],
    code: `import io.stdlib;

start(string[] args) -> {
    var render = (string name) -> \`hello \${name}\`;
    stdlib.print(render(args[0]));
    return 0;
};`,
  },
  {
    name: 'simple-lambda',
    description: 'Simple lambda with expression body',
    tags: ['lambda', 'basic'],
    code: `int32 add = (int32 a, int32 b) -> a + b;

start -> add(2, 3);`,
  },
  {
    name: 'function-types',
    description: 'Function types: functions as parameters, variables, return values and array elements',
    tags: ['lambda', 'function-type', 'higher-order', 'callback', 'type-alias'],
    code: `import io.stdlib;

type IntOp = (int32) -> int32;

int32 inc = (int32 x) -> x + 1;
int32 dec = (int32 x) -> x - 1;

// A parameter of function type.
int32 twice = ((int32) -> int32 f, int32 x) -> f(f(x));
// A function that returns a function: the declared type is what it returns.
IntOp adder = (int32 n) -> (int32 x) -> x + n;

start -> {
    // A variable holding a function: declared with its return type, like
    // the function itself, or with the function type (IntOp held = inc;).
    int32 held = inc;
    held = dec;
    IntOp plusFive = adder(5);
    ((int32) -> int32)[] table = [inc, dec, plusFive];
    stdlib.print(\`\${twice(inc, 40)} \${held(1)} \${table[2](10)}\`);
    return 0;
};`,
  },
  {
    name: 'block-lambda',
    description: 'Recursive explicitly typed top-level lambda binding with a block body',
    tags: ['lambda', 'block', 'recursion', 'recursive', 'top-level-binding'],
    code: `int32 factorial = (int32 n) -> {
    return n <= 1 ? 1 : n * factorial(n - 1);
};

start -> factorial(5) == 120 ? 0 : 1;`,
  },
  {
    name: 'type-cast',
    description: 'Casting between numbers, and from strings',
    tags: ['cast', 'types'],
    code: `import io.stdlib;

float64 toFloat = (int32 n) -> float64(n);
int32 fromFloat = (float64 f) -> int32(f);

start -> {
    stdlib.print(toFloat(7) / 2.0);     // 3.5
    stdlib.print(fromFloat(3.9));       // 3: casts to an integer drop the fraction
    stdlib.print(int8(300));            // 44: integers wrap to their width
    stdlib.print(int32("12") + 1);      // 13: a string is parsed
    return 0;
};`,
  },
  {
    name: 'array-operations',
    description: 'Working with arrays',
    tags: ['array', 'index'],
    code: `import io.stdlib;

int32[] nums = [1, 2, 3, 4, 5];

start -> {
    int32 first = nums[0];
    int64 len = nums.length;            // .length is int64
    nums[1] = 20;
    stdlib.print(\`\${first} \${len} \${nums}\`);   // 1 5 [1, 20, 3, 4, 5]
    return 0;
};`,
  },
  {
    name: 'template-literal',
    description: 'Template literals with interpolation',
    tags: ['template', 'string'],
    code: `import io.stdlib;

string name = "Alice";
int32 age = 30;

start -> {
    string msg = \`Hello \${name}, you are \${age + 1} next year!\`;
    stdlib.print(msg);
    return 0;
};`,
  },
  {
    name: 'ternary',
    description: 'Ternary expression',
    tags: ['ternary', 'conditional'],
    code: `int32 abs = (int32 x) -> x < 0 ? -x : x;

start -> abs(-4);`,
  },
  {
    name: 'member-access',
    description: 'Member access on objects',
    tags: ['member', 'access'],
    code: `import io.stdlib;

start(string[] args) -> {
    string s = "hello";
    int64 len = s.length;
    stdlib.print(\`Length: \${len}\`);
    return 0;
};`,
  },
  {
    name: 'public-binding',
    description: 'Public function binding with modifiers',
    tags: ['modifier', 'public', 'lambda'],
    code: `public int32 multiply = (int32 a, int32 b) -> a * b;
private final float64 PI = 3.141592653589793;

start -> multiply(2, 3);`,
  },
  {
    name: 'throw',
    description: 'Throwing errors (throw is a statement)',
    tags: ['throw', 'error'],
    code: `// throw is a statement, so a conditional throw goes through a function.
int32 fail = (string reason) -> {
    throw reason;
    return 0;
};

int32 divide = (int32 a, int32 b) -> b == 0 ? fail("division by zero") : a / b;

start -> divide(6, 3);`,
  },
  {
    name: 'import-alias',
    description: 'Importing a module with an alias',
    tags: ['import', 'alias', 'v2'],
    code: `import io.stdlib as std;

start(string[] args) -> {
    std.print("hello");
    return 0;
};`,
  },
  {
    name: 'import-wildcard',
    description: 'Wildcard import of all direct exports',
    tags: ['import', 'wildcard', 'v2'],
    code: `import io.stdlib.*;

start(string[] args) -> {
    print("hello");
    return 0;
};`,
  },
  {
    name: 'import-selective',
    description: 'Selective import of specific names',
    tags: ['import', 'selective', 'v2'],
    code: `import io.stdlib.{print, input};

start(string[] args) -> {
    var line = input("name: ");
    print(line);
    return 0;
};`,
  },
  {
    name: 'export-binding',
    description: 'Exporting a top-level binding',
    tags: ['export', 'modifier', 'v2'],
    code: `export int32 add = (int32 a, int32 b) -> a + b;
export final float64 TAU = 6.283185307179586;

start -> add(1, 2);`,
  },
  {
    name: 'increment-decrement',
    description: 'Prefix and postfix increment/decrement operators',
    tags: ['operator', 'increment', 'decrement', 'v2'],
    code: `start(string[] args) -> {
    var x = 5;
    x++;
    ++x;
    x--;
    --x;
    return x;
};`,
  },
  {
    name: 'varargs',
    description: 'A variadic parameter receives its arguments as one array',
    tags: ['varargs', 'v2'],
    code: `import io.stdlib;

// A variadic parameter receives its arguments as one array.
int32 sum = (int32... nums) -> nums.length == 0 ? 0 : car(nums) + total(cdr(nums));
int32 total = (int32[] nums) -> nums.length == 0 ? 0 : car(nums) + total(cdr(nums));

start -> {
    stdlib.print(sum(1, 2, 3));   // 6
    stdlib.print(sum());          // 0
    return 0;
};`,
  },
  {
    name: 'discard',
    description: 'Discard expression to ignore a value',
    tags: ['discard', 'v2'],
    code: `int32 computeSomething = () -> 42;

start(string[] args) -> {
    _ = computeSomething();
    return 0;
};`,
  },
  {
    name: 'java-type-aliases',
    description: 'Alias spellings of the primitive types',
    tags: ['types', 'alias', 'v2'],
    code: `// Alias spellings: each is the same type as its canonical name.
int x = 42;             // int32
long big = 9999999999;  // int64
double pi = 3.14159;    // float64
float f = 1.5;          // float32
byte b = 0xFF;          // uint8
short s = 256;          // int16

start -> 0;`,
  },
  {
    name: 'tagged-union',
    description: 'Tagged union declaration with generic parameters and variant construction',
    tags: ['union', 'generics', 'v2'],
    code: `union Option<T> { Some(T), None };
union Result<T, E> { Ok(T), Err(E) };
union Direction { North, South, East, West };

start(string[] args) -> {
  Option<int32> x = Option.Some(42);
  Option<int32> nothing = Option.None;
  Direction d = Direction.North;
};`,
  },
  {
    name: 'heterogeneous-array',
    description: 'Heterogeneous array with arr<?> type annotation',
    tags: ['array', 'generics', 'v2'],
    code: `start(string[] args) -> {
  arr<?> mixed = [1, "hello", true];
};`,
  },
  {
    name: 'alpha-concurrency-surface',
    description: 'spawn, Future<T>, Atomic<T>, thread_local, a type alias and numeric separators',
    tags: ['alpha-2', 'spawn', 'thread', 'future', 'atomic', 'thread_local', 'type-alias', 'numeric-literal'],
    code: `type Counter = int32;
thread_local Counter workerCache = 0;   // one copy per thread

start(string[] args) -> {
    Atomic<int32> shared = Atomic.new(1_000);
    Thread worker = spawn () -> {
        workerCache = shared.exchange(0x10_00);
        exit;
    };
    worker.join();
    Future<int32> reader = spawn () -> shared.load();
    Counter latest = reader.get();
    return latest == 4096 ? 0 : 1;
};`,
  },
];

export const EXAMPLES: Example[] = [...BASE_EXAMPLES, ...EXAMPLES_V3];
