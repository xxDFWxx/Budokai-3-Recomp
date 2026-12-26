#!/bin/bash
# build-release.sh TOOLCHAIN_DIR BUILD_DIR [RAYLIB_DIR]: the launcher as shipped: built with the pinned tools (toolchain/get-tools.sh)
# for glibc 2.34, stripped. The build folder's name goes into nothing that ships. Runs the core tests, then checks what it needs.
set -euo pipefail
T="$(cd "${1:?toolchain folder}" && pwd)"; mkdir -p "${2:?build folder}"; B="$(cd "$2" && pwd)"; HERE="$(cd "$(dirname "$0")" && pwd)"
export PATH="$T/bin:$PATH" B3_GLIBC=2.34 ZIG_GLOBAL_CACHE_DIR="$B/zig-cache" ZIG_LOCAL_CACHE_DIR="$B/zig-cache"
export PKG_CONFIG="$T/bin/pkgconf" PKG_CONFIG_SYSROOT_DIR="$T/sysroot" PKG_CONFIG_LIBDIR="$T/sysroot/usr/lib/pkgconfig" CMAKE_PREFIX_PATH="$T/sysroot/usr"
export PKG_CONFIG_PATH="$T/sysroot/usr/lib/pkgconfig:$T/sysroot/usr/share/pkgconfig"
map="-ffile-prefix-map=$HERE=launcher -ffile-prefix-map=$B=build ${3:+-ffile-prefix-map=$3=raylib}"
cmake -S "$HERE" -B "$B/out" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$T/bin/zcc" -DCMAKE_CXX_COMPILER="$T/bin/zc++" \
    -DCMAKE_C_FLAGS="$map" -DCMAKE_CXX_FLAGS="$map" -DCMAKE_SKIP_BUILD_RPATH=ON ${3:+-DB3L_RAYLIB_DIR="$3"}
ninja -C "$B/out" -j"${JOBS:-2}"
"$B/out/b3launcher_tests"
cp "$B/out/budokai3-launcher" "$B/budokai3-launcher"; strip "$B/budokai3-launcher"
libs=$(objdump -p "$B/budokai3-launcher" | awk '/NEEDED/ {print $2}' | sort | tr '\n' ' ')
glibc=$(objdump -T "$B/budokai3-launcher" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
echo "needs: $libs; newest symbol $glibc; $(stat -c %s "$B/budokai3-launcher") bytes"
[ "$(printf '%s\nGLIBC_2.34\n' "$glibc" | sort -V | tail -1)" = GLIBC_2.34 ] || { echo "needs a newer glibc than 2.34"; exit 1; }
