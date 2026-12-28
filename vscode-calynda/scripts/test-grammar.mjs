#!/usr/bin/env node
// Checks the generated parts of the grammar the way TextMate applies them:
// at each position the first pattern in the list that matches there wins.

import { readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const grammar = JSON.parse(readFileSync(join(root, 'syntaxes', 'calynda.tmLanguage.json'), 'utf8'));
let failed = 0;

function scopes(text, keys) {
  const patterns = keys.flatMap(key => grammar.repository[key].patterns)
    .filter(pattern => pattern.match && pattern.name)
    .map(pattern => ({ name: pattern.name, regex: new RegExp(pattern.match, 'y') }));
  const found = [];

  for (let at = 0; at < text.length;) {
    let hit = null;
    for (const pattern of patterns) {
      pattern.regex.lastIndex = at;
      const match = pattern.regex.exec(text);
      if (match && match[0].length > 0) { hit = { text: match[0], name: pattern.name }; break; }
    }
    if (hit) { found.push(`${hit.text} ${hit.name.replace(/\.calynda$/, '')}`); at += hit.text.length; }
    else at++;
  }
  return found;
}

function expect(text, keys, wanted) {
  const got = scopes(text, keys);
  if (JSON.stringify(got) !== JSON.stringify(wanted)) {
    console.error(`FAIL ${JSON.stringify(text)}\n  wanted ${JSON.stringify(wanted)}\n  got    ${JSON.stringify(got)}`);
    failed++;
  }
}

const op = ['operators'];
expect('a == b', op, ['== keyword.operator.comparison']);
expect('a != b', op, ['!= keyword.operator.comparison']);
expect('a <= b', op, ['<= keyword.operator.comparison']);
expect('a << b', op, ['<< keyword.operator.bitwise.shift']);
expect('a <<= b', op, ['<<= keyword.operator.assignment.compound']);
expect('a >>= b', op, ['>>= keyword.operator.assignment.compound']);
expect('a >< b', op, ['>< keyword.operator.swap']);
expect('a = !b', op, ['= keyword.operator.assignment', '! keyword.operator.logical']);
expect('a -> b - c', op, ['-> keyword.operator.arrow', '- keyword.operator.arithmetic']);
expect('a || b | c', op, ['|| keyword.operator.logical', '| keyword.operator.bitwise']);
expect('a ~& b', op, ['~& keyword.operator.bitwise']);
expect('i++ + 1', op, ['++ keyword.operator.increment-decrement', '+ keyword.operator.arithmetic']);
expect('a < b ? c : d', op, ['< keyword.operator.comparison', '? keyword.operator.ternary', ': keyword.operator.ternary']);

const words = ['keywords', 'types', 'constants', 'builtins'];
expect('thread_local int32 hits', words, ['thread_local storage.modifier', 'int32 storage.type.primitive']);
expect('free(p)', words, ['free keyword.other.memory']);
// A memory operation's name is an ordinary name when it is not called.
expect('cell.store', words, []);
expect('typeof null', words, ['typeof support.function.builtin', 'null constant.language.null']);
expect('Future uint', words, ['Future storage.type.builtin', 'uint storage.type.primitive']);

if (failed > 0) process.exit(1);
console.log('grammar: operator order and word lists are scoped correctly');
