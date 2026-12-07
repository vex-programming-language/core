# vex-programming-language/core

Native `.vex` v1.2 rewrite of the Vex core platform stack and standard library (`core.annotation`, `core.lang`, `core.math`, `core.re`, `core.reactive`, plus 21 platform modules backed by `core.re`, OS page-pooled `MemoryArena`, `context.arena` / `context.temp`, 16-byte generation-checked class handles, and `T[]` typed block pointers).

## Repository Split

- **`vex-programming-language/core`** (`core/`): pure `.vex` v1.2 platform modules (`#package core.<dir>`) plus thin C23/Objective-C OS shims in `shim/`.
- **`vex-lib/vexspoke`** (`vexspoke/`): preserved C23 library snapshot moved out of `vex/vexspoke/`.
- **Retired directories:** `c23/` and `generic/` were retired during the `.vex` rewrite (replaced by native `.vex` generics, `Class.equals`, and `deconstruct(x)`).

## `.vex` v1.2 Highlights

- Postfix typed block pointers `T[]` (`i32[] t = i32[43];`), empty block literal `{}` (`t = {};`), and mutable `chars(n)`.
- Sub-block range views `arr[first, last]` and single-argument `Array.copy(src)` with inferred element type `T`.
- Universal `deconstruct(x)` on class handles, `T[]` blocks, `chars`, and `self.field` (automatically invoking `close(self)` on classes before release).
- Editor TextMate grammar & LSP: `language/editors/vex/syntaxes/vex.tmLanguage.json` (mirrored in `language/compiler/vex.tmLanguage.json`) and `language/editors/vex/vex_lsp.py`.
- Ceremonial `annotation { ... }`: each entry inside `annotation { ... }` carries an ASCII Javadoc `/** ... */` with `@param` docs.

## Build & Test

Run all 24 automated suites across pure `-O2`, `--debug`, and `--debug --sanitize` (verifying byte-for-byte identical stdout):

```zsh
/Users/vexgraph/~vexlang/core/build_test.sh
```

Run a single suite (for example `math` or `regex`):

```zsh
/Users/vexgraph/~vexlang/core/build_test.sh regex
```
