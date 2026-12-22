# vex-programming-language/core

Native `.vex` v0.1.5 standard library and platform stack (`vex.primitive`, `vex.lang`, `vex.sys`, `vex.net`, `vex.error`, `vex.re`, `vex.structures`, `vex.graphics`, `vex.concurrent`, `vex.io`, `vex.reflection`, `vex.terminal`) backed by OS page-pooled `MemoryArena`, 16-byte generation-checked class handles, and `array<T>` / `T[]` slices.

## Repository Map

| Repository | Role | Source Language |
| :--- | :--- | :--- |
| **[`vex-programming-language/vex`](https://github.com/vex-programming-language/vex)** | Compiler (`vexc`), C23 runtime, specs, corpus, editor bundle & LSP | C23, `.vex` fixtures, Python |
| **[`vex-programming-language/core`](https://github.com/vex-programming-language/core)** (this repo) | Native `.vex` v0.1.3 stdlib + platform modules & thin OS shims in `shim/` | `.vex` + C23/ObjC shims |
| **[`vex-lib/vexspoke`](https://github.com/vex-lib/vexspoke)** | Preserved legacy C23 library snapshot (no `.vex` sources) | C23 |

- **Retired directories:** `c23/`, `generic/`, and legacy C/ObjC `shim/` wrappers were retired in favor of native `.vex` generics and pure-Vex `vex.sys` OS bindings.
- **`.gitattributes`:** `*.vex` files are marked `text eol=lf diff=java linguist-detectable=true linguist-language=Vex`.

## `.vex` v0.1.5 Highlights

- **Standalone Generic Math & Geometry Primitives (`vex.primitive`):** Replaced nested `Vector.vex`/`Matrix.vex` with standalone `#primitive class` files (`Vec2.vex`, `Vec3.vex`, `Vec4.vex`, `Mat2.vex`, `Mat3.vex`, `Mat4.vex`, `Rect.vex`) constrained to `#scalar T`, with all shorthand aliases (`vec2f..vec4q`, `mat2f..mat4d`, `rectf..rectq`) removed.
- **Pure-Vex `vex.sys`, `vex.net`, & `vex.error`:** Moves OS bindings (`MacOS`, `Linux`, `Windows`, `RawAbi`, `Sys`), networking (`Url`, `Tls`, `Http`, `WebSocket`, `FrameInbox`), and typed `Error` hierarchies into pure `.vex` without C shim files.
- **Pure-Vex Apple Metal & IOSurface (`vex.graphics.native.Metal`):** Eliminates `shim/metal.h` and `shim/metal.m` (zero Objective-C `.m` Metal shim and zero `-framework Metal` link flags). `Metal.vex` talks directly to macOS's built-in `Metal.framework/Metal`, `IOSurface.framework/IOSurface`, `CoreFoundation.framework/CoreFoundation`, and `libobjc.A.dylib` via `vex.lang.ObjC`, `vex.sys.MacOS`, and `vex.sys.RawAbi`; `vex_runtime.c` (`virtual<T>`) and `vexrun-gpu` use the same pure-C23 `dlopen` + `objc_msgSend` bridge.
- **Shared Pure-Vex Shader IR (`vex.graphics.shader`):** Introduces the canonical GPU Shader IR (`ShaderType`, `ShaderModule`), fail-closed validator (`ShaderValidator`), 4 frontends (`WgslFrontend`, `GlslFrontend`, `HlslFrontend`, `MslFrontend`), 3 backends (`MslBackend` for Apple Metal MSL, `SpirvBackend` for binary SPIR-V 1.5 `u32[]` / little-endian `u8[]`, and `DiscreteBackend` for `#discrete` `.vex` kernels), and single-call facade (`ShaderCompiler`) in `graphics/shader/`.
- **Migrated Core Math & Windowing APIs:** `Math.vex`, `ObjC.vex`, `Window.vex`, and `Point.vex` use generic `vec2<T>`..`vec4<T>` and `rect<T>` throughout.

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
