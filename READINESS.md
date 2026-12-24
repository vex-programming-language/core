# core Readiness Matrix

`Test-Passing` means the automated suite builds and passes; remaining platform or feature limits are listed under `Lacks`.

| Directory | Status | Automated Suite | Lacks |
| :--- | :--- | :--- | :--- |
| `annotation` | Test-Passing | `vexc check` (`Annotation.vex`) | User-defined macro expansion hooks |
| `re` | Test-Passing | `ALL vex.re TESTS PASSED` (`test/re/Main.vex`) | Custom OS huge-page allocator backend |
| `math` | Test-Passing | `PASS math` | SIMD 4-wide fast batch variants |
| `event` | Test-Passing | `PASS event` | Multi-window handler priority ordering |
| `oop` | Test-Passing | `PASS oop` | Runtime class registry reflection lookup |
| `spoke` | Test-Passing | `PASS spoke` | Async subsystem hot-swap lifecycle hook |
| `engine` | Test-Passing | `PASS engine` | High-precision mach sleep frame pacing |
| `util` | Test-Passing | `PASS util` | Crypto-grade CSPRNG seeding in Random |
| `lang` | Test-Passing | `PASS lang` | Unicode grapheme cluster iteration |
| `objects` | Test-Passing | `PASS objects` | Timed wait on Future fulfillment |
| `exception` | Test-Passing | `PASS exception` | Symbolicated native stack frame capture |
| `nio` | Test-Passing | `PASS nio` | Memory-mapped file backing mode |
| `io` | Test-Passing | `PASS io` | Windows XDG path integration tests |
| `struct` | Test-Passing | `PASS struct` | Concurrent lock-free Octree queries |
| `deferred` | Test-Passing | `PASS deferred` | Bounded per-drain deadline budget |
| `algo` | Test-Passing | `PASS algo` | Multi-threaded BVH SAH binning |
| `search` | Test-Passing | `PASS search` | Diacritic-folding Unicode normalization |
| `cli` | Test-Passing | `PASS cli` | Interactive ANSI TUI progress bars |
| `regex` | Test-Passing | `PASS regex` | Unicode `\p{...}` property classes |
| `reactive` | Test-Passing | `PASS reactive` | Batched cross-channel transaction scopes |
| `reflection` | Test-Passing | `PASS reflection` | Compiler-emitted static metadata tables |
| `time` | Test-Passing | `PASS time` | IANA timezone offset database |
| `thread` | Test-Passing | `PASS thread` | Work-stealing deque across Compute pool |
| `input` | Test-Passing | `PASS input` | Live macOS HID hardware polling |
| `net` | Test-Passing | `PASS net` | External live TLS endpoint test |
| `system` | Test-Passing | `PASS system` | Non-macOS Linux/Windows discovery shims |
