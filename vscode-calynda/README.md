# Calynda Syntax

Minimal VS Code extension that provides syntax highlighting and language configuration for Calynda.

## What it provides

- `.cal` file association
- Line and block comment support
- Bracket and quote auto-closing
- Auto-indent inside `{}`, `[]` and `()`, and continuation of `/* ... */` comments
- Syntax highlighting for:
  - keywords and modifiers, including `spawn` and `thread_local`
  - primitive and built-in types, including `num`, `Thread`, `Mutex`, `Future<T>` and `Atomic<T>`
  - function types such as `(int32, string) -> bool`, in bindings, parameters and `type` aliases
  - declared names: a binding given a lambda is a function, any other is a variable; `type`, `union` and `layout` names are types
  - parameters, including `var`, `|var`, `Type...` and the shorthand lambda `x -> x + 1`
  - union variants (`Shape.Square(3)`, `Option.None`), layout fields and generic parameters
  - calls and member access (`stdlib.print(point.x)`)
  - `arr<?>`, `ptr<T>`, `ptr<T, checked>`, `mmio<T>` and the manual-memory operations where they are called
  - `asm` bodies, as assembly: mnemonics, registers (x86-64, AArch64, RISC-V), numbers, labels, directives and comments
  - built-in call identifiers such as `typeof`, `isarray`, `issametype`, `fence`, `cacheclean`, `cachefinal`, `car` and `cdr`
  - booleans, `null`, the discard `_` and `ALL_CAPS` constants
  - numeric literals, including underscore separators
  - strings, chars and template literals, with escapes (an unknown escape is marked) and nested `${ ... }`
  - operators, including the swap operator `><`

Capitalised names are highlighted as types, which is the convention the language's own types follow.

## Install in VS Code

Build a package and install it:

```sh
npx @vscode/vsce package
code --install-extension calynda-syntax-*.vsix
```

Reload the window (`Developer: Reload Window`) and open a `.cal` file. To remove it again: `code --uninstall-extension local.calynda-syntax`.

To try a change without installing, open this folder in VS Code and press `F5`: a second window starts with the extension loaded.

## How the grammar is maintained

The keyword, type, alias and builtin word lists in `syntaxes/calynda.tmLanguage.json` are generated from the compiler. Do not edit them by hand. After the compiler's language surface changes, build the compiler and run:

```sh
node scripts/sync-grammar.mjs
```

The script reads `calynda surface` (from `CALYNDA_BIN`, or `../compiler/build/calynda`) and rewrites the word lists and the version in `package.json`. `node scripts/sync-grammar.mjs --check` fails if anything is out of date.

```sh
node scripts/test-grammar.mjs
```

This tokenizes Calynda snippets with the grammar, the way VS Code does, and checks the scope each piece gets: that `==` and `<<=` are one operator each, that `add` in `int32 add = (int32 a, int32 b) -> a + b;` is a function and `a` a parameter, that an `asm` body is read as assembly, and so on. It needs nothing but Node. `node scripts/test-grammar.mjs --dump file.cal` prints every token of a file with its scopes, which is the quickest way to see why something has the colour it has.

The names of the memory operations (`malloc`, `free`, `deref`, `store`, `offset`, `addr`, `cleanup`, `stackalloc`, `calloc`, `realloc`) are not reserved words. They are highlighted only where they are called.

The rest of the grammar follows the language definition in `../compiler/calynda.ebnf`.
