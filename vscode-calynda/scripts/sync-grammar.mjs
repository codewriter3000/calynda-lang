#!/usr/bin/env node
// Rewrites the word lists in syntaxes/calynda.tmLanguage.json, and the
// version in package.json, from the compiler, so the highlighter never keeps
// its own list of keywords, types or builtins.
//
//   node scripts/sync-grammar.mjs           rewrite
//   node scripts/sync-grammar.mjs --check   fail if anything is out of date
//
// Needs a built compiler: CALYNDA_BIN, or ../compiler/build/calynda.

import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const check = process.argv.includes('--check');
const compiler = process.env.CALYNDA_BIN || join(root, '..', 'compiler', 'build', 'calynda');
const grammarPath = join(root, 'syntaxes', 'calynda.tmLanguage.json');
const packagePath = join(root, 'package.json');

if (!existsSync(compiler)) {
  console.error(`sync-grammar: no compiler at ${compiler}.`);
  console.error('Build it with `make -C ../compiler calynda`, or set CALYNDA_BIN.');
  process.exit(check ? 1 : 2);
}

const surface = JSON.parse(execFileSync(compiler, ['surface'], { encoding: 'utf8' }));
const names = list => list.map(entry => entry.name);
const inCategory = (...categories) =>
  names(surface.keywords.filter(keyword => categories.includes(keyword.category)));
const words = list => `\\b(?:${list.join('|')})\\b`;

const typeKeywords = inCategory('type');
const primitiveTypes = [
  ...typeKeywords.filter(name => name === 'void'),
  ...names(surface.types),
  ...names(surface.typeAliases),
  ...names(surface.constraintTypes),
];
const builtinTypes = names(surface.builtinTypes);
const typeConstructors = typeKeywords.filter(name => name !== 'var' && name !== 'void');
const constants = inCategory('constant');

// The scope of each generated list, as `repository key` -> `scope name` -> pattern.
const generated = {
  keywords: {
    'keyword.control.calynda': words(inCategory('declaration', 'control')),
    'storage.modifier.calynda': words(inCategory('modifier')),
    // `var` stands where a type would: `var total = 0`, `(var value)`.
    'storage.type.var.calynda': words(['var']),
    'keyword.other.calynda': words(typeConstructors),
    // Memory operations are ordinary names unless they are being called.
    'keyword.other.memory.calynda': `${words(names(surface.memoryOperations))}(?=\\s*\\()`,
  },
  builtins: {
    'support.function.builtin.calynda': words(names(surface.builtinFunctions)),
  },
  types: {
    'storage.type.primitive.calynda': words(primitiveTypes),
    'storage.type.builtin.calynda': words(builtinTypes),
  },
  constants: {
    'constant.language.boolean.calynda': words(constants.filter(name => name !== 'null')),
    'constant.language.null.calynda': words(constants.filter(name => name === 'null')),
  },
};

// Operators, longest first: TextMate takes the first pattern that matches at
// a position, so `==` has to be tried before `=`, `<<=` before `<<` and `<=`,
// `!=` before `!`.
const operators = [
  ['keyword.operator.assignment.compound.calynda', '(?:<<=|>>=|\\+=|-=|\\*=|/=|%=|&=|\\|=|\\^=)'],
  ['keyword.operator.arrow.calynda', '->'],
  ['keyword.operator.increment-decrement.calynda', '(?:\\+\\+|--)'],
  ['keyword.operator.spread.calynda', '\\.\\.\\.'],
  ['keyword.operator.comparison.calynda', '(?:==|!=|<=|>=)'],
  ['keyword.operator.swap.calynda', '><'],
  ['keyword.operator.logical.calynda', '(?:\\|\\||&&)'],
  ['keyword.operator.bitwise.shift.calynda', '(?:<<|>>)'],
  ['keyword.operator.bitwise.calynda', '(?:~&|~\\^|\\||&|\\^|~)'],
  ['keyword.operator.comparison.calynda', '(?:<|>)'],
  ['keyword.operator.logical.calynda', '!'],
  ['keyword.operator.assignment.calynda', '='],
  ['keyword.operator.arithmetic.calynda', '(?:\\+|-|\\*|/|%)'],
  ['keyword.operator.ternary.calynda', '[?:]'],
];

const grammar = JSON.parse(readFileSync(grammarPath, 'utf8'));

for (const [key, scopes] of Object.entries(generated)) {
  const fresh = Object.entries(scopes).map(([name, match]) => ({ name, match }));
  // Word lists go first; hand-written patterns (the discard `_`, user type
  // names) keep their place after them.
  const kept = grammar.repository[key].patterns.filter(pattern => !(pattern.name in scopes));

  grammar.repository[key].patterns = [...fresh, ...kept];
}
grammar.repository.operators.patterns = operators.map(([name, match]) => ({ name, match }));

// Rules that name a declared thing start with "any type name", written as
// `(?:void|...|[A-Z]...`: rewrite the word list wherever it appears.
const anyType = [...primitiveTypes, ...builtinTypes, ...typeConstructors].join('|');
const anyTypeList = /\(\?:void\|[A-Za-z0-9_|]+\|\[A-Z\]/g;
const rewriteTypeLists = node => {
  if (Array.isArray(node)) { node.forEach(rewriteTypeLists); return; }
  if (!node || typeof node !== 'object') return;
  for (const key of ['match', 'begin', 'end']) {
    if (typeof node[key] === 'string') {
      node[key] = node[key].replace(anyTypeList, `(?:${anyType}|[A-Z]`);
    }
  }
  Object.values(node).forEach(rewriteTypeLists);
};
if (primitiveTypes[0] !== 'void') {
  console.error('sync-grammar: the type list must start with void, which marks it in the grammar.');
  process.exit(2);
}
rewriteTypeLists(grammar.repository);

const manifest = JSON.parse(readFileSync(packagePath, 'utf8'));
manifest.version = surface.version;

const outputs = [
  [grammarPath, `${JSON.stringify(grammar, null, 2)}\n`],
  [packagePath, `${JSON.stringify(manifest, null, 2)}\n`],
];
let stale = 0;
for (const [path, text] of outputs) {
  if (readFileSync(path, 'utf8') === text) continue;
  if (check) {
    console.error(`sync-grammar: ${path} is out of date. Run \`node scripts/sync-grammar.mjs\`.`);
    stale++;
  } else {
    writeFileSync(path, text);
    console.log(`wrote ${path}`);
  }
}
process.exit(stale > 0 ? 1 : 0);
