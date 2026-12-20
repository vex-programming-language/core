# core Preferences & `.vex` v0.1.2 Style Rulings

1. **One class per file:** filename stem matches public class name case-sensitively; `#package core.<dir>` matches directory path.
2. **Javadoc ceremony:** `/** ... */` strictly above declarations -- including every entry inside `annotation { ... }` -- with `@field`, `@param`, and `@return`. Zero `//` comments and zero in-body comments; ASCII-only (`--` instead of em-dash).
3. **Block pointers over raw C pointers:** use postfix `T[]` (`T[n]` to instantiate, `{}` to clear, `arr[first, last]` for sub-ranges, `Array.copy(src)` for copies). Fixed-size `T[N]` types and prefix `[]T` are forbidden.
4. **Implicit cleanup & `#closeable`:** rely on `deconstruct(obj)` and compiler end-of-scope auto-drop for regular classes; never declare custom `deconstruct(self)` or boilerplate `close(self)` methods on ordinary structs/objects. Only annotate a class `#closeable` with `fn close(self)` when it owns an OS/GPU/file/network resource that callers must explicitly close (the compiler rejects unclosed `#closeable` handles).
5. **Static-style method calls:** invoke class methods as `ClassName.method(instance, ...)`.
6. **Thin shims only:** C23/ObjC shims live under `shim/` with zero `->` (use `(*p).field`), zero `//`, zero in-body comments, and zero null-deref UB.
