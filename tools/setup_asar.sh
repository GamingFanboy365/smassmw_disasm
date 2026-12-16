#!/bin/sh
# Fetch and build the pinned asar assembler into tools/bin/asar.
# Requires git, cmake and a C++ compiler.
set -eu
ASAR_TAG=v1.91
HERE=$(cd "$(dirname "$0")" && pwd)
WORK="$HERE/../build/asar-src"
if [ ! -d "$WORK/.git" ]; then
    git clone --depth 1 --branch "$ASAR_TAG" https://github.com/RPGHacker/asar.git "$WORK"
    # Only the standalone executable is needed; skip the test targets.
    sed -i.bak 's/^add_subdirectory(asar-tests)/#&/' "$WORK/src/CMakeLists.txt"
fi
mkdir -p "$WORK/build"
cd "$WORK/build"
cmake ../src -DCMAKE_BUILD_TYPE=Release -DASAR_GEN_DLL=OFF -DASAR_GEN_LIB=OFF >/dev/null
cmake --build . --parallel
mkdir -p "$HERE/bin"
cp asar/bin/asar "$HERE/bin/asar"
"$HERE/bin/asar" --version | head -1
