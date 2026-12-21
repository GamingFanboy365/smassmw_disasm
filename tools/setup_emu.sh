#!/bin/sh
# Fetch and build the pinned snes9x libretro core into tools/bin/snes9x_libretro.so,
# with the debug hooks in tools/emu/snes9x_hooks.patch (coverage map, watchpoints).
# Requires git, make and a C++ compiler. Used by the Python harness in tools/emu.
set -eu
SNES9X_REPO=https://github.com/libretro/snes9x.git
SNES9X_COMMIT=af870e0e46e02c64818d02db221040cc06d4aafc
HERE=$(cd "$(dirname "$0")" && pwd)
WORK="$HERE/../build/snes9x-src"
PATCH="$HERE/emu/snes9x_hooks.patch"
if [ ! -d "$WORK/.git" ]; then
    git init -q "$WORK"
    git -C "$WORK" fetch -q --depth 1 "$SNES9X_REPO" "$SNES9X_COMMIT"
    git -C "$WORK" checkout -q FETCH_HEAD
fi
cd "$WORK"
if ! git apply --reverse --check "$PATCH" 2>/dev/null; then
    # Not applied yet (or an older version of it): start from the pinned tree.
    git checkout -q -f "$SNES9X_COMMIT" -- . 2>/dev/null || git checkout -q -f FETCH_HEAD -- .
    rm -f s9xhooks.h
    git apply "$PATCH"
    make -C libretro clean >/dev/null
fi
make -C libretro -j"$(nproc 2>/dev/null || echo 2)" >build.log 2>&1 || { tail -20 build.log; exit 1; }
mkdir -p "$HERE/bin"
cp libretro/snes9x_libretro.so "$HERE/bin/snes9x_libretro.so"
echo "built $HERE/bin/snes9x_libretro.so (snes9x $SNES9X_COMMIT + hooks)"
