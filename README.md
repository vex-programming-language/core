# vex-programming-language/core

Native `.vex` v0.1.3 rewrite of the Vex core platform stack and standard library (`core.annotation`, `core.lang`, `core.math`, `core.re`, `core.reactive`, `core.graphics`, plus platform modules backed by `core.re`, OS page-pooled `MemoryArena`, `context.arena` / `context.temp`, 16-byte generation-checked class handles, and `T[]` typed block pointers).

## Repository Map

| Repository | Role | Source Language |
| :--- | :--- | :--- |
| **[`vex-programming-language/vex`](https://github.com/vex-programming-language/vex)** | Compiler (`vexc`), C23 runtime, specs, corpus, editor bundle & LSP | C23, `.vex` fixtures, Python |
| **[`vex-programming-language/core`](https://github.com/vex-programming-language/core)** (this repo) | Native `.vex` v0.1.3 stdlib + platform modules & thin OS shims in `shim/` | `.vex` + C23/ObjC shims |
| **[`vex-lib/vexspoke`](https://github.com/vex-lib/vexspoke)** | Preserved legacy C23 library snapshot (no `.vex` sources) | C23 |

- **Retired directories:** `c23/` and `generic/` were retired during the `.vex` rewrite (replaced by native `.vex` generics, `Class.equals`, and `deconstruct(x)`).
- **`.gitattributes`:** `*.vex` files are marked `text eol=lf diff=java linguist-detectable=true linguist-language=Vex`.

## `.vex` v0.1.3 Highlights

- **`core.graphics.Color` (`graphics/Color.vex`):** 120+ Crayola and standard `#final color` constants (with chained primary aliases such as `white = WHITE = 0xFFFFFFFF`) plus `#hotcode` `clamp01`, `rgba`, `rgb`, `rgba8`, `fromRgba8`, `fromHSV`, `fromCMYK`, `fromOKLCH`, `lerp`, and `luminance`.
- **Two color primitives & `bytes == u64`:** Native `rgba8` (4-byte packed `u32` `0xRRGGBBAA` for buffers and GPU pipelines) and `color` (16-byte `f32` RGBA), plus transparent `bytes` / `u64` equivalence.
- **`#closeable` resource safety:** Compile-time enforcement of `#override bool close(self)`, unclosed locals, double-close, and use-after-close.
- **Chained declarations:** Module and local chained initializers (`#final color white = WHITE = 0xFFFFFFFF;`).
- **Typed blocks & memory ownership:** Postfix `T[]` blocks, empty block literal `{}`, sub-block range views `arr[first, last]`, universal `deconstruct(x)`, and call-only `(discard)`.
- **Editor TextMate grammar & LSP:** `language/editors/vex/syntaxes/vex.tmLanguage.json` (mirrored in `language/compiler/vex.tmLanguage.json`) and `language/editors/vex/vex_lsp.py`.

## Build & Test

Expects sibling `../language/build/vexc` built from `vex-programming-language/vex`. Run all automated suites across pure `-O2`, `--debug`, and `--debug --sanitize` (verifying byte-for-byte identical stdout):

```zsh
./build_test.sh
```

Run a single suite (for example `math` or `regex`):

```zsh
./build_test.sh regex
```
