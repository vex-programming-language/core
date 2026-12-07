# core Readiness Matrix

| Directory | Status | Automated Suite | Lacks |
| :--- | :--- | :--- | :--- |
| `annotation` | Ready | `vexc check` (`Annotation.vex`) | User-defined macro expansion hooks |
| `re` | Ready | `ALL vex.re TESTS PASSED` (`test/re/Main.vex`) | Custom OS huge-page allocator backend |
| `math` | Ready | `PASS math` | SIMD 4-wide fast batch variants |
| `event` | Ready | `PASS event` | Multi-window handler priority ordering |
| `oop` | Ready | `PASS oop` | Runtime class registry reflection lookup |
| `spoke` | Ready | `PASS spoke` | Async subsystem hot-swap lifecycle hook |
| `engine` | Ready | `PASS engine` | High-precision mach sleep frame pacing |
| `util` | Ready | `PASS util` | Crypto-grade CSPRNG seeding in Random |
| `lang` | Ready | `PASS lang` | Unicode grapheme cluster iteration |
| `objects` | Ready | `PASS objects` | Timed wait on Future fulfillment |
| `exception` | Ready | `PASS exception` | Symbolicated native stack frame capture |
| `nio` | Ready | `PASS nio` | Memory-mapped file backing mode |
| `io` | Ready | `PASS io` | Windows XDG path integration tests |
| `struct` | Ready | `PASS struct` | Concurrent lock-free Octree queries |
| `deferred` | Ready | `PASS deferred` | Bounded per-drain deadline budget |
| `algo` | Ready | `PASS algo` | Multi-threaded BVH SAH binning |
| `search` | Ready | `PASS search` | Diacritic-folding Unicode normalization |
| `cli` | Ready | `PASS cli` | Interactive ANSI TUI progress bars |
| `regex` | Ready | `PASS regex` | Unicode `\p{...}` property classes |
| `reactive` | Ready | `PASS reactive` | Batched cross-channel transaction scopes |
| `reflection` | Ready | `PASS reflection` | Compiler-emitted static metadata tables |
| `time` | Ready | `PASS time` | IANA timezone offset database |
| `thread` | Ready | `PASS thread` | Work-stealing deque across Compute pool |
| `input` | Ready | `PASS input` | Live macOS HID hardware polling |
| `net` | Ready | `PASS net` | External live TLS endpoint test |
| `system` | Ready | `PASS system` | Non-macOS Linux/Windows discovery shims |
