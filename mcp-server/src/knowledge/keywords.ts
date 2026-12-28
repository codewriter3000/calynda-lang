import { SURFACE } from './generated/surface';

/*
 * Every list here comes from the compiler (`calynda surface`, by way of
 * generated/surface.ts). Only prose that the compiler has no reason to
 * know, such as how parameter forms read, is written by hand below.
 */

export const KEYWORDS: readonly string[] = SURFACE.keywords.map(k => k.name);

/** Reserved only where they are called: `malloc(16)`, but `x.store(1)` is a member. */
export const MEMORY_OPERATIONS: readonly string[] = SURFACE.memoryOperations.map(o => o.name);

/** Canonical primitive type names. */
export const CANONICAL_TYPES: readonly string[] = SURFACE.types.map(t => t.name);

/** Alias spellings, each the same type as a canonical name. */
export const TYPE_ALIASES: Readonly<Record<string, string>> = Object.fromEntries(
  SURFACE.typeAliases.map(a => [a.name, a.type])
);

/** Every word that names a primitive type, canonical or alias. */
export const PRIMITIVE_TYPES: readonly string[] = [
  ...CANONICAL_TYPES,
  ...SURFACE.typeAliases.map(a => a.name),
];

/** Names the compiler predeclares as types. They are identifiers, not reserved words. */
export const BUILTIN_TYPES: readonly string[] = [
  ...SURFACE.builtinTypes.map(t => t.name),
  ...SURFACE.constraintTypes.map(t => t.name),
];

export const BUILTIN_FUNCTIONS: readonly string[] = SURFACE.builtinFunctions.map(f => f.name);

export const ALL_RESERVED: readonly string[] = [...KEYWORDS, ...PRIMITIVE_TYPES];

export const KEYWORD_DOCS: Readonly<Record<string, string>> = Object.fromEntries([
  ...SURFACE.keywords.map(k => [k.name, k.summary] as const),
  ...SURFACE.memoryOperations.map(o => [o.name, `${o.summary} Allowed only inside a \`manual\` block.`] as const),
  ...SURFACE.constraintTypes.map(t => [t.name, t.summary] as const),
  ...SURFACE.builtinTypes.map(t => [t.name, t.summary] as const),
]);

export const BUILTIN_CALL_DOCS: Readonly<Record<string, string>> = Object.fromEntries([
  ...SURFACE.builtinFunctions.map(f => [
    f.name,
    `\`${f.name}(${Array.from({ length: f.arity }, (_, i) => 'abcd'[i]).join(', ')})\`: ${f.summary}`,
  ] as const),
  ...SURFACE.moduleMembers.map(m => [
    `${m.module.split('.').pop()}.${m.name}`,
    `From \`import ${m.module};\`. ${m.summary}`,
  ] as const),
]);

export const PARAMETER_FORMS = [
  {
    syntax: '(Type name) -> ...',
    description: 'A typed parameter.',
  },
  {
    syntax: '(Type... name) -> ...',
    description: 'A varargs parameter; it must be last.',
  },
  {
    syntax: '(Type name = expr) -> ...',
    description: 'A parameter with a default value.',
  },
  {
    syntax: '(var name) -> ...  or  name -> ...',
    description: 'An untyped parameter. It holds a value of any type; ask with `typeof` / `isint` / `isstring`, and cast before arithmetic: `int32(name) + 1`.',
  },
  {
    syntax: '(|var name) -> ...',
    description: 'An early-return parameter. Calling `name(value)` returns `value` from the function that declared the parameter.',
  },
] as const;

export const DECLARATION_DOCS = [
  {
    name: 'Binding',
    syntax: 'Type name = value;   var name = value;   Type name;',
    description: 'A binding. With an explicit type and no `final`, the initial value may be omitted and is 0, false or null.',
  },
  {
    name: 'Type alias',
    syntax: 'type Name = ExistingType;',
    description: 'A second name for an existing type. Top-level only.',
  },
  {
    name: 'Thread-local storage',
    syntax: 'thread_local Type name = constant;',
    description: 'A top-level binding with a separate copy in every thread. The type must be a number, bool or char, and the initial value a literal.',
  },
] as const;

export const NUMERIC_LITERAL_NOTES = [
  'Underscores may separate digits: `1_000`, `0xFF_FF`, `3.141_592`.',
  'An integer literal is `int32`, `int64` or `uint64` depending on its size, and is accepted wherever its value fits; `int8 x = 300;` is an error.',
  'Integers keep their declared width: arithmetic and casts wrap, so `int8(300)` is 44.',
] as const;
