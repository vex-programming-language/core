#!/usr/bin/env zsh
set -euo pipefail

ROOT_LANG="/Users/vexgraph/~vexlang/language"
CORE_DIR="/Users/vexgraph/~vexlang/core"
VEXC="/Users/vexgraph/~vexlang/language/build/vexc"
PKG_ROOT="/Users/vexgraph/~vexlang"
OUT="$CORE_DIR/build"
MAIN="$CORE_DIR/test/Main.vex"
FILTER="${1:-all}"

mkdir -p "$OUT"
cd "$ROOT_LANG"

CC_FILES=(
    --cc-file "$ROOT_LANG/runtime/vex_os_shim.c"
    --cc-file "$CORE_DIR/shim/time_os.c"
    --cc-file "$CORE_DIR/shim/thread_os.c"
    --cc-file "$CORE_DIR/shim/net_posix.c"
    --cc-file "$CORE_DIR/shim/tls_apple.m"
    --cc-file "$CORE_DIR/shim/system_mac.c"
    --cc-file "$CORE_DIR/shim/discovery.m"
    --cc-file "$CORE_DIR/shim/image_mac.m"
    --cc-file "$CORE_DIR/shim/metal.m"
    --cc-file "$CORE_DIR/shim/vulkan.c"
)

FRAMEWORKS=(
    -framework Foundation
    -framework AppKit
    -framework CoreGraphics
    -framework IOKit
    -framework Metal
    -framework IOSurface
    -framework QuartzCore
    -framework Security
    -framework Network
    -framework ImageIO
    -framework CoreFoundation
)

"$VEXC" build -I "$CORE_DIR" -L "$PKG_ROOT" "${CC_FILES[@]}" "${FRAMEWORKS[@]}" -o "$OUT/core_test_rel" "$MAIN"
"$VEXC" build -I "$CORE_DIR" -L "$PKG_ROOT" "${CC_FILES[@]}" "${FRAMEWORKS[@]}" --debug -o "$OUT/core_test_dbg" "$MAIN"
"$VEXC" build -I "$CORE_DIR" -L "$PKG_ROOT" "${CC_FILES[@]}" "${FRAMEWORKS[@]}" --debug --sanitize -o "$OUT/core_test_san" "$MAIN"

"$OUT/core_test_rel" "$FILTER" > "$OUT/rel.out"
"$OUT/core_test_dbg" "$FILTER" > "$OUT/dbg.out"
"$OUT/core_test_san" "$FILTER" > "$OUT/san.out"

diff -u "$OUT/rel.out" "$OUT/dbg.out"
diff -u "$OUT/rel.out" "$OUT/san.out"
cat "$OUT/rel.out"
