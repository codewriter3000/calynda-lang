#!/usr/bin/env node
// Tokenizes Calynda source with the grammar and checks the scope each piece
// of text gets. It applies the grammar the way TextMate does: at each
// position the earliest match wins, the rule that ends the current block
// first among equals, then the rules in the order they are listed.
//
// The engine below covers what the grammar uses: match, begin/end, name,
// contentName, captures (with nested patterns) and include. VS Code runs
// the regular expressions with Oniguruma; they are written in the subset
// that JavaScript reads the same way.
//
//   node scripts/test-grammar.mjs                 run the checks
//   node scripts/test-grammar.mjs --dump file     print a file's tokens

import { readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const grammar = JSON.parse(readFileSync(join(root, 'syntaxes', 'calynda.tmLanguage.json'), 'utf8'));

const compiled = new Map();
function regex(source) {
  if (!compiled.has(source)) compiled.set(source, new RegExp(source, 'dg'));
  return compiled.get(source);
}

// The rules a list of patterns stands for, with every include followed.
function expand(patterns, rules = []) {
  for (const pattern of patterns || []) {
    if (pattern.include === '$self') expand(grammar.patterns, rules);
    else if (pattern.include) {
      const target = grammar.repository[pattern.include.slice(1)];
      if (!target) throw new Error(`grammar includes ${pattern.include}, which does not exist`);
      if (target.match || target.begin) rules.push(target);
      else expand(target.patterns, rules);
    } else if (pattern.match || pattern.begin) rules.push(pattern);
    else expand(pattern.patterns, rules);
  }
  return rules;
}

const frame = (rule, outer) => {
  const named = rule.name ? [...outer, rule.name] : outer;
  return { rule, named, content: rule.contentName ? [...named, rule.contentName] : named };
};

// Tokenizes line[from, line.length) with `stack`, which it updates.
function scan(line, from, stack, emit) {
  let at = from;

  while (at <= line.length) {
    const top = stack[stack.length - 1];
    let best = null;
    const consider = (kind, rule, source) => {
      const pattern = regex(source);
      pattern.lastIndex = at;
      const match = pattern.exec(line);
      if (match && (!best || match.index < best.match.index)) best = { kind, rule, match };
    };

    if (top.rule.end) consider('end', top.rule, top.rule.end);
    for (const rule of expand(top.rule.patterns)) {
      consider(rule.match ? 'match' : 'begin', rule, rule.match || rule.begin);
    }
    if (!best) break;

    const { kind, rule, match } = best;
    if (match.index > at) emit(line.slice(at, match.index), top.content);
    if (kind === 'end') {
      emitMatch(line, match, top.named, rule.endCaptures || rule.captures, emit);
      stack.pop();
    } else if (kind === 'begin') {
      const pushed = frame(rule, top.content);
      emitMatch(line, match, pushed.named, rule.beginCaptures || rule.captures, emit);
      stack.push(pushed);
    } else {
      emitMatch(line, match, rule.name ? [...top.content, rule.name] : top.content,
        rule.captures, emit);
      if (match[0].length === 0) {
        if (match.index < line.length) emit(line[match.index], top.content);
        at = match.index + 1;
        continue;
      }
    }
    at = match.index + match[0].length;
  }
  if (at < line.length) emit(line.slice(at), stack[stack.length - 1].content);
}

// Emits the matched text, split where its capture groups give some of it
// more scopes.
function emitMatch(line, match, scopes, captures, emit) {
  const start = match.index;
  const perChar = Array.from(match[0], () => scopes);

  for (const [index, capture] of Object.entries(captures || {})) {
    const span = match.indices[Number(index)];
    if (!span || span[0] === span[1]) continue;
    if (capture.name) {
      // One new scope list for each list it extends, so the characters
      // that shared one still share one.
      const extended = new Map();
      for (let i = span[0]; i < span[1]; i++) {
        const before = perChar[i - start];
        if (!extended.has(before)) extended.set(before, [...before, capture.name]);
        perChar[i - start] = extended.get(before);
      }
    }
    if (capture.patterns) {
      const base = perChar[span[0] - start];
      let cursor = span[0];
      scan(line.slice(0, span[1]), span[0], [frame({ patterns: capture.patterns }, base)],
        (text, inner) => {
          for (let i = 0; i < text.length; i++) perChar[cursor + i - start] = inner;
          cursor += text.length;
        });
    }
  }
  for (let i = 0; i < perChar.length;) {
    let end = i + 1;
    while (end < perChar.length && perChar[end] === perChar[i]) end++;
    emit(match[0].slice(i, end), perChar[i]);
    i = end;
  }
}

export function tokenize(source) {
  const stack = [frame({ patterns: grammar.patterns }, [grammar.scopeName])];
  const tokens = [];

  for (const line of source.split('\n')) {
    scan(line, 0, stack, (text, scopes) => {
      if (text.trim() !== '') tokens.push({ text: text.trim(), scopes });
    });
  }
  return tokens;
}

const short = scope => scope.replace(/\.calynda$/, '');

if (process.argv[2] === '--dump') {
  for (const token of tokenize(readFileSync(process.argv[3], 'utf8'))) {
    console.log(`${JSON.stringify(token.text)}\t${token.scopes.map(short).join(' ')}`);
  }
  process.exit(0);
}

let failed = 0;
let checked = 0;

// Each expectation is [text, innermost scope] or [text, innermost scope,
// a scope that must enclose it]. They are looked for in order, so a piece
// of text that appears twice can be checked twice.
function expect(source, expectations) {
  const tokens = tokenize(source);
  let from = 0;

  for (const [text, scope, enclosing] of expectations) {
    const index = tokens.findIndex((token, i) => i >= from && token.text === text);
    const token = tokens[index];
    const got = token ? short(token.scopes[token.scopes.length - 1]) : '(no such token)';
    const enclosed = !enclosing || (token && token.scopes.map(short).includes(enclosing));

    checked++;
    if (got !== scope || !enclosed) {
      console.error(`FAIL ${JSON.stringify(source)}\n  ${JSON.stringify(text)}: wanted ${scope}` +
        `${enclosing ? ` inside ${enclosing}` : ''}\n  got ${token ? token.scopes.map(short).join(' ') : got}`);
      failed++;
    }
    if (index >= 0) from = index + 1;
  }
}

// Operators: the longest one that fits is one operator.
expect('a == b', [['==', 'keyword.operator.comparison']]);
expect('a != b', [['!=', 'keyword.operator.comparison']]);
expect('a <= b', [['<=', 'keyword.operator.comparison']]);
expect('a << b', [['<<', 'keyword.operator.bitwise.shift']]);
expect('a <<= b', [['<<=', 'keyword.operator.assignment.compound']]);
expect('a >>= b', [['>>=', 'keyword.operator.assignment.compound']]);
expect('a >< b', [['><', 'keyword.operator.swap']]);
expect('a = !b', [['=', 'keyword.operator.assignment'], ['!', 'keyword.operator.logical']]);
expect('f(a) - c', [['-', 'keyword.operator.arithmetic']]);
expect('a || b | c', [['||', 'keyword.operator.logical'], ['|', 'keyword.operator.bitwise']]);
expect('a ~& b', [['~&', 'keyword.operator.bitwise']]);
expect('i++ + 1', [['++', 'keyword.operator.increment-decrement'], ['+', 'keyword.operator.arithmetic']]);
expect('a < b ? c : d', [['<', 'keyword.operator.comparison'], ['?', 'keyword.operator.ternary'],
  [':', 'keyword.operator.ternary']]);

// Word lists generated from the compiler.
expect('thread_local int32 hits;', [['thread_local', 'storage.modifier'],
  ['int32', 'storage.type.primitive'], ['hits', 'entity.name.variable']]);
expect('free(p)', [['free', 'keyword.other.memory']]);
// A memory operation's name is an ordinary name when it is not called.
expect('cell.store', [['store', 'variable.other.property']]);
expect('typeof(null)', [['typeof', 'support.function.builtin'], ['null', 'constant.language.null']]);
expect('Future<uint> pending = start_job();', [['Future', 'storage.type.builtin'],
  ['uint', 'storage.type.primitive'], ['pending', 'entity.name.variable']]);
expect('return true;', [['return', 'keyword.control'], ['true', 'constant.language.boolean']]);

// Bindings: a name given a lambda is a function, any other a variable.
expect('int32 add = (int32 a, int32 b) -> a + b;', [['int32', 'storage.type.primitive'],
  ['add', 'entity.name.function'], ['int32', 'storage.type.primitive'], ['a', 'variable.parameter'],
  ['b', 'variable.parameter'], ['->', 'keyword.operator.arrow'], ['a', 'variable.other']]);
expect('export int64 sum = manual (int64 count) -> {', [['export', 'keyword.control'],
  ['sum', 'entity.name.function'], ['manual', 'keyword.control'], ['count', 'variable.parameter']]);
expect('int32 total = (a + b) * 2;', [['total', 'entity.name.variable'], ['a', 'variable.other']]);
expect('var twice = x -> x * 2;', [['var', 'storage.type.var'], ['twice', 'entity.name.function'],
  ['x', 'variable.parameter'], ['x', 'variable.other']]);
expect('var count = 0;', [['var', 'storage.type.var'], ['count', 'entity.name.variable']]);
expect('int32 counter;', [['counter', 'entity.name.variable']]);
expect('Option<Shape>[] found = [];', [['Option', 'entity.name.type'], ['Shape', 'entity.name.type'],
  ['found', 'entity.name.variable']]);
expect('ptr<int32, checked> p = malloc(8);', [['ptr', 'keyword.other'], ['int32', 'storage.type.primitive'],
  ['checked', 'storage.modifier'], ['p', 'entity.name.variable'], ['malloc', 'keyword.other.memory']]);
expect('if (total == limit) {', [['total', 'variable.other']]);
expect('start(string[] args) -> {', [['start', 'entity.name.function.start'], ['args', 'variable.parameter']]);
expect('start -> 0;', [['start', 'keyword.control'], ['->', 'keyword.operator.arrow']]);
expect('boot -> { return 1; };', [['boot', 'keyword.control']]);

// Parameters, the first one included.
expect('f = (string name, int32... rest, var any, |var block) -> 0;', [
  ['string', 'storage.type.primitive'], ['name', 'variable.parameter'], ['...', 'keyword.operator.spread'],
  ['rest', 'variable.parameter'], ['var', 'storage.type.var'], ['any', 'variable.parameter'],
  ['|var', 'storage.type.var'], ['block', 'variable.parameter']]);
// A type on its own in parentheses is not a type and a parameter.
expect('show(Shape)', [['show', 'entity.name.function.call'], ['Shape', 'entity.name.type']]);
expect('int32(value)', [['int32', 'storage.type.primitive'], ['value', 'variable.other']]);

// Function types.
expect('type IntOp = (int32) -> int32;', [['type', 'keyword.control'], ['IntOp', 'entity.name.type.alias'],
  ['int32', 'storage.type.primitive'], ['->', 'keyword.operator.arrow'], ['int32', 'storage.type.primitive']]);
expect('(int32, string) -> bool held = check;', [['->', 'keyword.operator.arrow'],
  ['bool', 'storage.type.primitive'], ['held', 'entity.name.variable'], ['check', 'variable.other']]);
expect('(int32) -> int32 adder = (int32 n) -> (int32 x) -> x + n;', [['adder', 'entity.name.function'],
  ['n', 'variable.parameter'], ['x', 'variable.parameter'], ['x', 'variable.other']]);
expect('int32 apply = ((int32) -> int32 f, IntOp g, int32 x) -> f(g(x));', [['apply', 'entity.name.function'],
  ['f', 'variable.parameter'], ['IntOp', 'entity.name.type'], ['g', 'variable.parameter'],
  ['x', 'variable.parameter'], ['f', 'entity.name.function.call'], ['g', 'entity.name.function.call']]);
expect('((int32) -> int32)[] table = [inc, dec];', [['table', 'entity.name.variable'], ['inc', 'variable.other']]);
expect('int32 at = (((int32) -> int32)[] fs, int32 i) -> fs[i](1);', [['at', 'entity.name.function'],
  ['fs', 'variable.parameter'], ['i', 'variable.parameter']]);

// Unions, layouts and aliases.
expect('export union Result<T, E> { Ok(T), Err(E), Empty };', [['union', 'keyword.control'],
  ['Result', 'entity.name.type.union'], ['T', 'entity.name.type.parameter'], ['E', 'entity.name.type.parameter'],
  ['Ok', 'variable.other.enummember'], ['T', 'entity.name.type.parameter'], ['Err', 'variable.other.enummember'],
  ['Empty', 'variable.other.enummember']]);
expect('union Shape {\n    Circle(float64),\n    Square(int32)\n};\nint32 after = 1;', [
  ['Shape', 'entity.name.type.union'], ['Circle', 'variable.other.enummember', 'meta.union'],
  ['float64', 'storage.type.primitive'], ['Square', 'variable.other.enummember'],
  ['after', 'entity.name.variable']]);
expect('layout Point { int32 x; int64 y; };\nPoint origin;', [['layout', 'keyword.control'],
  ['Point', 'entity.name.type.layout'], ['int32', 'storage.type.primitive'], ['x', 'variable.other.property'],
  ['y', 'variable.other.property', 'meta.layout'], ['Point', 'entity.name.type'],
  ['origin', 'entity.name.variable']]);
expect('Shape s = Shape.Square(3);', [['Shape', 'entity.name.type'], ['s', 'entity.name.variable'],
  ['Shape', 'entity.name.type'], ['Square', 'variable.other.enummember']]);
expect('arr<?> mixed = [1, MAX_SIZE];', [['arr', 'keyword.other'], ['?', 'storage.type.wildcard'],
  ['mixed', 'entity.name.variable'], ['MAX_SIZE', 'variable.other.constant']]);

// Packages, imports, calls and members.
expect('package com.example.app;', [['package', 'keyword.control'], ['com.example.app', 'entity.name.type.package']]);
expect('import io.stdlib;', [['import', 'keyword.control'], ['io.stdlib', 'entity.name.namespace.import']]);
expect('import com.example.shapes as geometry;', [['as', 'keyword.control'],
  ['geometry', 'entity.name.namespace.alias']]);
expect('stdlib.print(counter.value);', [['stdlib', 'variable.other'], ['print', 'entity.name.function.call'],
  ['counter', 'variable.other'], ['value', 'variable.other.property']]);
expect('Thread t = spawn worker;', [['Thread', 'storage.type.builtin'], ['t', 'entity.name.variable'],
  ['spawn', 'keyword.control']]);
expect('Atomic<int32> hits = Atomic.new(0);', [['Atomic', 'storage.type.builtin'], ['hits', 'entity.name.variable'],
  ['Atomic', 'storage.type.builtin'], ['new', 'entity.name.function.call']]);

// Literals.
expect('x = 1_000 + 0xFF + 0b1010 + 0o17 + 2.5e-3;', [['1_000', 'constant.numeric.integer.decimal'],
  ['0xFF', 'constant.numeric.integer.hex'], ['0b1010', 'constant.numeric.integer.binary'],
  ['0o17', 'constant.numeric.integer.octal'], ['2.5e-3', 'constant.numeric.float']]);
expect('s = "a\\n\\q";', [['a', 'string.quoted.double'], ['\\n', 'constant.character.escape'],
  ['\\q', 'invalid.illegal.escape']]);
expect("c = '\\u0041';", [['\\u0041', 'constant.character.escape', 'string.quoted.single']]);
expect('t = `total ${ sum({ a }) + 1 } done`;', [['total', 'string.quoted.template'],
  ['${', 'punctuation.section.interpolation.begin'], ['sum', 'entity.name.function.call', 'meta.interpolation'],
  ['a', 'variable.other', 'meta.interpolation'], ['1', 'constant.numeric.integer.decimal', 'meta.interpolation'],
  ['}', 'punctuation.section.interpolation.end'], ['done', 'string.quoted.template']]);
expect('// int32 note = 1;\n/* union X */ int32 real = 2;', [['//', 'punctuation.definition.comment'],
  ['int32 note = 1;', 'comment.line.double-slash'],
  ['union X', 'comment.block'], ['real', 'entity.name.variable']]);

// Assembly bodies are assembly, and Calynda resumes after them.
expect('int32 leave = asm(int32 code) -> {\n    mov eax, 60   # exit\n    syscall\n};\nint32 next = 1;', [
  ['leave', 'entity.name.function'], ['asm', 'keyword.control'], ['int32', 'storage.type.primitive'],
  ['code', 'variable.parameter'], ['->', 'keyword.operator.arrow'],
  ['mov', 'keyword.other.mnemonic.asm', 'meta.embedded.block.asm'], ['eax', 'variable.language.register.asm'],
  ['60', 'constant.numeric.asm'], ['# exit', 'comment.line.asm'], ['syscall', 'keyword.other.mnemonic.asm'],
  ['next', 'entity.name.variable']]);
expect('asm {\n  loop: sub x0, x0, #1\n    .balign 4\n    cbnz x0, loop // again\n};\nreturn 0;', [
  ['loop', 'entity.name.label.asm'], ['sub', 'keyword.other.mnemonic.asm'],
  ['x0', 'variable.language.register.asm'], ['#1', 'constant.numeric.asm'],
  ['.balign', 'keyword.control.directive.asm'], ['cbnz', 'keyword.other.mnemonic.asm'],
  ['loop', 'variable.other.asm'], ['// again', 'comment.line.asm'], ['return', 'keyword.control']]);

// Manual memory.
expect('manual checked {\n    ptr<int32> p = cleanup(malloc(16), free);\n    store(offset(p, 1), deref(p));\n};', [
  ['manual', 'keyword.control'], ['checked', 'storage.modifier'], ['p', 'entity.name.variable'],
  ['cleanup', 'keyword.other.memory'], ['malloc', 'keyword.other.memory'], ['free', 'variable.other'],
  ['store', 'keyword.other.memory'], ['offset', 'keyword.other.memory'], ['deref', 'keyword.other.memory']]);
expect('_ = compute();', [['_', 'variable.language.discard'], ['compute', 'entity.name.function.call']]);

// VS Code's regular expressions reject a look-behind whose length can vary.
const lookbehinds = [...JSON.stringify(grammar).matchAll(/\(\?<[=!]((?:[^()\\]|\\\\.)*)\)/g)];
for (const [whole, body] of lookbehinds) {
  checked++;
  if (/[*+?{]/.test(body.replace(/\\\\./g, '').replace(/\[[^\]]*\]/g, ''))) {
    console.error(`FAIL look-behind of variable length: ${whole}`);
    failed++;
  }
}

if (failed > 0) process.exit(1);
console.log(`grammar: ${checked} checks passed`);
