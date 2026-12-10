# vex-programming-language/core

Native `.vex` v0.1.2 rewrite of the Vex core platform stack and standard library (`core.annotation`, `core.lang`, `core.math`, `core.re`, `core.reactive`, plus 21 platform modules backed by `core.re`, OS page-pooled `MemoryArena`, `context.arena` / `context.temp`, 16-byte generation-checked class handles, and `T[]` typed block pointers).

## Repository Map

| Repository | Role | Source Language |
| :--- | :--- | :--- |
| **[`vex-programming-language/vex`](https://github.com/vex-programming-language/vex)** | Compiler (`vexc`), C23 runtime, specs, corpus, editor bundle & LSP | C23, `.vex` fixtures, Python |
| **[`vex-programming-language/core`](https://github.com/vex-programming-language/core)** (this repo) | Native `.vex` v0.1.2 stdlib + 21 platform modules (`26` package dirs) & thin OS shims in `shim/` | `.vex` + C23/ObjC shims |
| **[`vex-lib/vexspoke`](https://github.com/vex-lib/vexspoke)** | Preserved legacy C23 library snapshot (no `.vex` sources) | C23 |

- **Retired directories:** `c23/` and `generic/` were retired during the `.vex` rewrite (replaced by native `.vex` generics, `Class.equals`, and `deconstruct(x)`).
- **`.gitattributes`:** `*.vex` files are marked `text eol=lf diff=java linguist-detectable=true linguist-language=Vex`.

## `.vex` v0.1.2 Highlights

- Postfix typed block pointers `T[]` (`i32[] t = i32[43];`), empty block literal `{}` (`t = {};`), and mutable `utf8[]` buffers with `UTF8`.
- Sub-block range views `arr[first, last]` and single-argument `Array.copy(src)` with inferred element type `T`.
- Universal `deconstruct(x)` on class handles, `T[]` blocks, and `self.field` (automatically invoking `close(self)` on classes before release).
- Call-only `(discard)` (`[DISCARD]` rejects discarding variables or objects).
- Ceremonial `annotation { ... }`: each entry inside `annotation { ... }` carries an ASCII Javadoc `/** ... */` with `@param` docs.
- Editor TextMate grammar & LSP: `language/editors/vex/syntaxes/vex.tmLanguage.json` (mirrored in `language/compiler/vex.tmLanguage.json`) and `language/editors/vex/vex_lsp.py`.

## Build & Test

Expects sibling `../language/build/vexc` built from `vex-programming-language/vex`. Run all 24 automated suites across pure `-O2`, `--debug`, and `--debug --sanitize` (verifying byte-for-byte identical stdout):

```zsh
./build_test.sh
```

Run a single suite (for example `math` or `regex`):

```zsh
./build_test.sh regex
```
