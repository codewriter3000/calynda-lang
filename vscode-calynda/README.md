# Calynda Syntax

Minimal VS Code extension that provides syntax highlighting and language configuration for Calynda.

## What it provides

- `.cal` file association
- Line and block comment support
- Bracket and quote auto-closing
- Syntax highlighting for:
  - keywords and modifiers, including `spawn` and `thread_local`
  - primitive and built-in types, including `num`, `Thread`, `Mutex`, `Future<T>`, and `Atomic<T>`
  - tagged unions, `arr<?>`, `ptr<T>`, `mmio<T>`, `layout`, and manual-memory syntax
  - untyped `var` and `|var` parameters
  - built-in call identifiers such as `typeof`, `isarray`, `issametype`, `fence`, `cacheclean`, `cachefinal`, `car`, and `cdr`
  - booleans and `null`
  - numeric literals, including underscore separators
  - strings, chars, and template literals
  - operators, including the swap operator `><`
  - declarations and typed parameters across primitive, generic, and user-defined types

## Install locally in VS Code

1. Open this folder in VS Code: `vscode-calynda`
2. Press `F5` to launch an Extension Development Host
3. Open any `.cal` file in that host window

## Package it

If you want a `.vsix` package:

1. Install `vsce`: `npm install -g @vscode/vsce`
2. From this folder, run: `vsce package`
3. Install the generated `.vsix` in VS Code

## How the grammar is maintained

The keyword, type, alias and builtin word lists in `syntaxes/calynda.tmLanguage.json` are generated from the compiler. Do not edit them by hand. After the compiler's language surface changes, build the compiler and run:

```sh
node scripts/sync-grammar.mjs
```

The script reads `calynda surface` (from `CALYNDA_BIN`, or `../compiler/build/calynda`) and rewrites the word lists and the version in `package.json`. `node scripts/sync-grammar.mjs --check` fails if anything is out of date.

```sh
node scripts/test-grammar.mjs
```

This checks operator scoping in the grammar, for example that `==`, `!=`, `<=`, `>=`, `<<` and `>>` are each highlighted as one operator, and that the generated word lists get the right scopes.

The names of the memory operations (`malloc`, `free`, `deref`, `store`, `offset`, `addr`, `cleanup`, `stackalloc`, `calloc`, `realloc`) are not reserved words. They are highlighted only where they are called.

The rest of the grammar follows the language definition in `../compiler/calynda.ebnf`.
