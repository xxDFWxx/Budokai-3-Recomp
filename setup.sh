#!/bin/bash
# Budokai 3 PS2 recomp: reproducible build inside an Ubuntu 24.04 distrobox (Steam Deck) or on Ubuntu 24.04.
# Re-runnable: every stage skips work that is already done.
#
# Usage (inside the container, from this folder):
#   ./setup.sh            all stages
#   ./setup.sh build      only rebuild the game (after editing runtime code under work/PS2Recomp)
#
# Environment overrides:
#   B3_ELF   path to SLUS_209.98   (default: $B3_TEST/disc/SLUS_209.98)
#   B3_TEST  the folder run.sh lives in (default: game/ next to this script; a developer's setup.local, not shipped, may set another)
#   JOBS     parallel compile jobs  (default: 4; each job can use ~1-1.5 GB RAM)
#   B3_WORK  the build folder       (default: work/ next to this script)
#   B3_TOOLCHAIN=<folder>  build with the pinned tools from toolchain/ (Zig; no apt, no sudo, plain SteamOS); install-engine.sh
#            sets it. Unset = Ubuntu 24.04 packages and clang, as in the alpha.
#   B3_PORTABLE=1   release-style build: x86-64-v3 instead of the Deck's CPU, no PGO (default 0)
#   B3_PGO_PROFILE  compiler training profile (default: work/pgo/b3.profdata). Derived from the game: PRIVATE, stays on
#            this machine, never in a repo or patch. Missing or unusable = normal build (znver2 without PGO).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
[ -f "$HERE/setup.local" ] && . "$HERE/setup.local"   # developer defaults (not in the player package)
B3_TEST="${B3_TEST:-$HERE/game}"
ELF="${B3_ELF:-$B3_TEST/disc/SLUS_209.98}"
WORK="${B3_WORK:-$HERE/work}"
SRC="$WORK/PS2Recomp"
UPSTREAM_URL=https://github.com/ran-j/PS2Recomp
UPSTREAM_COMMIT=a25c97a4284aab547cbf6f50758238c8cf4ac827
CONFIG="$HERE/config/budokai3_ee_v6.toml"
FUNCTION_MAP="$HERE/ghidra/budokai3_functions_mid.csv"   # lui2 map + 6 PTRMID_ rows (scripts/find_mid_pointer_targets.py)
ELF_SHA256_GH=6056c2ebc55b6452acc2cc95164a11a4bf7238f095e212f1c47ba4459f7d4379       # Greatest Hits SLUS_209.98 (unmodified; PCSX2 CRC C97EF0A4)
ELF_SHA256_DELUXE=b3de2d5e17b2374abcc2a61a430752edf862544ad6dad081bba7abd3d96dd81a   # maintainer's own use only, with B3_ALLOW_DELUXE=1
JOBS="${JOBS:-4}"
# PCSX2's GS (GPU renderer, PS2X_GS=pcsx2), built from a sparse checkout; our glue is in gs_pcsx2/.
PCSX2_URL=https://github.com/PCSX2/pcsx2.git
PCSX2_COMMIT=d6579d876b7f88ef1065ea0bdf91668cf36b827b
PCSX2_SRC="$WORK/pcsx2-gs"
RAYLIB_COMMIT=c1ab645ca298a2801097931d1079b10ff7eb9df8   # tag 5.5, the version PS2Recomp asks for
PGO_PROFILE="${B3_PGO_PROFILE:-$WORK/pgo/b3.profdata}"
ONLY="${1:-all}"

TOOLCHAIN="${B3_TOOLCHAIN:-}"
CC_NAME=clang; CXX_NAME=clang++; TOOLS_CMAKE=(); LINK_CMAKE=(-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld)
if [ -n "$TOOLCHAIN" ]; then
    export PATH="$TOOLCHAIN/bin:$PATH" CC="$TOOLCHAIN/bin/zcc" CXX="$TOOLCHAIN/bin/zc++"
    export PKG_CONFIG="$TOOLCHAIN/bin/pkgconf" PKG_CONFIG_SYSROOT_DIR="$TOOLCHAIN/sysroot"
    export PKG_CONFIG_PATH="$TOOLCHAIN/sysroot/usr/lib/pkgconfig:$TOOLCHAIN/sysroot/usr/share/pkgconfig"
    export PKG_CONFIG_LIBDIR="$TOOLCHAIN/sysroot/usr/lib/pkgconfig" CMAKE_PREFIX_PATH="$TOOLCHAIN/sysroot/usr"
    export ZIG_GLOBAL_CACHE_DIR="$WORK/zig-cache" ZIG_LOCAL_CACHE_DIR="$WORK/zig-cache"
    CC_NAME="$CC"; CXX_NAME="$CXX"
    TOOLS_CMAKE=(-DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX")
    LINK_CMAKE=(-DCMAKE_SKIP_BUILD_RPATH=ON)   # the game must use the system's libraries, never the ones it was linked against
fi

stage() { echo; echo "=== $* ==="; }

packages() {
    if [ -n "$TOOLCHAIN" ]; then stage "1/6 build tools (fixed versions, no root)"; "$HERE/toolchain/get-tools.sh" "$TOOLCHAIN"; return; fi
    stage "1/6 build tools (apt)"
    local need=(clang lld cmake ninja-build g++ python3 git pkg-config \
                libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev libasound2-dev \
                binutils-mipsel-linux-gnu gdb \
                libegl-dev libopengl-dev libpng-dev libzstd-dev libxxhash-dev zlib1g-dev libjpeg-turbo8-dev \
                libwebp-dev libfreetype-dev)
    local missing=()
    for p in "${need[@]}"; do dpkg -s "$p" >/dev/null 2>&1 || missing+=("$p"); done
    if [ ${#missing[@]} -eq 0 ]; then echo "all present"; return; fi
    echo "installing: ${missing[*]}"
    sudo apt-get update
    sudo apt-get install -y "${missing[@]}"
}

unsupported_elf() {
    echo "SLUS_209.98 hash is $1"
    echo "expected $ELF_SHA256_GH (USA Greatest Hits, SLUS-20998)."
    echo "The config in config/ only fits that executable."
    exit 1
}
check_elf() {
    stage "0/6 game executable"
    [ -f "$ELF" ] || { echo "not found: $ELF (set B3_ELF)"; exit 1; }
    local sha; sha=$(sha256sum "$ELF" | cut -d' ' -f1)
    case "$sha" in
        "$ELF_SHA256_GH")     echo "ok: $ELF (Greatest Hits)" ;;
        "$ELF_SHA256_DELUXE") [ "${B3_ALLOW_DELUXE:-0}" = 1 ] || unsupported_elf "$sha"
                              echo "ok: $ELF (B3_ALLOW_DELUXE build)" ;;
        *) unsupported_elf "$sha" ;;
    esac
}

source_tree() {
    stage "2/6 PS2Recomp $UPSTREAM_COMMIT + our runtime patches"
    mkdir -p "$WORK"
    if [ ! -d "$SRC/.git" ]; then git clone "$UPSTREAM_URL" "$SRC"; fi
    cd "$SRC"
    if [ "$(git rev-parse HEAD)" != "$UPSTREAM_COMMIT" ]; then
        git fetch --quiet origin || true
        git -c advice.detachedHead=false checkout -q "$UPSTREAM_COMMIT"
    fi
    if git apply --reverse --check "$HERE/patches/all-runtime-changes.diff" 2>/dev/null; then
        echo "patches already applied"
    else
        git apply --check "$HERE/patches/all-runtime-changes.diff"
        git apply "$HERE/patches/all-runtime-changes.diff"
        echo "patches applied:"; git status --short | grep -v '^??' || true
    fi
}

pcsx2_source() {
    stage "2b/6 PCSX2 GS sources ($PCSX2_COMMIT, sparse checkout)"
    if [ ! -d "$PCSX2_SRC/.git" ]; then
        git clone --filter=blob:none --no-checkout --quiet "$PCSX2_URL" "$PCSX2_SRC"
    fi
    (cd "$PCSX2_SRC" &&
        git sparse-checkout set --no-cone '/pcsx2/GS/' '/common/' '/3rdparty/fmt/' '/3rdparty/glad/' '/3rdparty/imgui/' \
            '/3rdparty/simpleini/' '/3rdparty/fast_float/' '/3rdparty/xbyak/' '/3rdparty/include/' \
            '/bin/resources/shaders/opengl/' '/bin/resources/shaders/common/' '/pcsx2/*.h' '/pcsx2/*.cpp' \
            '/pcsx2/ImGui/' '/pcsx2/Host/' '/pcsx2/Input/' '/pcsx2/DebugTools/' '/pcsx2/CDVD/*.h' '/pcsx2/SIO/**/*.h' \
            '/pcsx2/SIO/*.h' '/pcsx2/USB/*.h' '/pcsx2/CMakeLists.txt' '/cmake/' '/COPYING*' '/3rdparty/soundtouch/' &&
        { [ "$(git rev-parse HEAD 2>/dev/null)" = "$PCSX2_COMMIT" ] || git -c advice.detachedHead=false checkout -q "$PCSX2_COMMIT"; })
    # Our small PCSX2 change (patches/pcsx2-gs-changes.diff: the GIF Transfer guard, round 37). Applied once; skipped when
    # already in the tree.
    # Required since round 39: alpha-1 shipped without it (not in the package list) and so built without the guard.
    [ -s "$HERE/patches/pcsx2-gs-changes.diff" ] || { echo "missing patches/pcsx2-gs-changes.diff (PCSX2 GIF guard): incomplete package"; exit 1; }
    if [ -s "$HERE/patches/pcsx2-gs-changes.diff" ]; then
        (cd "$PCSX2_SRC" &&
            if git apply --reverse --check "$HERE/patches/pcsx2-gs-changes.diff" 2>/dev/null; then echo "PCSX2 patch already applied"
            else git apply "$HERE/patches/pcsx2-gs-changes.diff" && echo "PCSX2 patch applied"; fi) || { echo "PCSX2 patch does not apply"; exit 1; }
    fi
    echo "ok: $PCSX2_SRC"
}

recompiler() {
    stage "3/6 recompiler tool (ps2_recomp)"
    # Built from its own upstream copy plus patches/recompiler-changes.diff (VU0 divide, max/min, float to int).
    local want; want=$(sha256sum "$HERE/patches/recompiler-changes.diff" | cut -d' ' -f1)
    if [ -x "$WORK/tools-build/ps2xRecomp/ps2_recomp" ] && [ "$(cat "$WORK/tools-build.ok" 2>/dev/null)" = "$want" ]; then
        echo "already built"; return
    fi
    rm -f "${WORK:?}/tools-build.ok"
    if [ ! -d "$WORK/PS2Recomp-tools/.git" ]; then
        git clone --quiet "$SRC" "$WORK/PS2Recomp-tools"
        (cd "$WORK/PS2Recomp-tools" && git -c advice.detachedHead=false checkout -q "$UPSTREAM_COMMIT")
    fi
    (cd "$WORK/PS2Recomp-tools" && git checkout -q -- ps2xRecomp && git apply "$HERE/patches/recompiler-changes.diff")
    cmake -S "$WORK/PS2Recomp-tools" -B "$WORK/tools-build" -G Ninja -DCMAKE_BUILD_TYPE=Release "${TOOLS_CMAKE[@]}" \
        -DPS2X_BUILD_ANALYZER=ON -DPS2X_BUILD_RECOMP=ON -DPS2X_BUILD_RUNTIME=OFF \
        -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF
    ninja -C "$WORK/tools-build" -j"$JOBS" ps2_recomp
    echo "$want" > "$WORK/tools-build.ok"
}

generate() {
    stage "4/6 generate C++ from SLUS_209.98"
    local out="$WORK/generated"
    # Fingerprint of the inputs: regenerate when the config, the function map, the executable or our
    # recompiler patch change.
    local stamp; stamp=$(cat "$CONFIG" "$FUNCTION_MAP" "$ELF" "$HERE/patches/recompiler-changes.diff" | sha256sum | cut -d' ' -f1)
    if [ -f "$out/register_functions.cpp" ] && [ "$(cat "$WORK/generated.ok" 2>/dev/null)" = "$stamp" ]; then
        echo "already generated"; return
    fi
    if [ -d "$out" ]; then
        # Keep the previous output for comparison; regenerate into an empty folder.
        rm -rf "${WORK:?}/generated.prev"; mv "$out" "$WORK/generated.prev"
        echo "inputs changed: previous output kept in $WORK/generated.prev"
    fi
    rm -f "${WORK:?}/generated.ok"
    mkdir -p "$out"
    sed -e "s#^input = .*#input = \"$ELF\"#" \
        -e "s#^ghidra_output = .*#ghidra_output = \"$FUNCTION_MAP\"#" \
        -e "s#^output = .*#output = \"$out/\"#" \
        "$CONFIG" > "$WORK/budokai3.toml"
    "$WORK/tools-build/ps2xRecomp/ps2_recomp" "$WORK/budokai3.toml" > "$WORK/recomp.log" 2>&1
    tail -1 "$WORK/recomp.log"
    grep -q 'Recompilation completed successfully' "$WORK/recomp.log" || { echo "recompiler failed, see $WORK/recomp.log"; exit 1; }
    echo "$(ls "$out" | wc -l) files generated (48790 expected with the mid map and config v6)"
    echo "$stamp" > "$WORK/generated.ok"
}

install_generated() {
    stage "5/6 copy generated code into the runtime tree"
    local runner="$SRC/ps2xRuntime/src/runner" inc="$SRC/ps2xRuntime/include"
    # Copy only files whose content changed, so unchanged files keep their timestamps and ninja
    # rebuilds as little as possible. Touching any header in include/ forces a full rebuild.
    # (one Python step: comparing ~48,800 files with one cmp + cp each took minutes)
    local copied
    copied=$(python3 -I - "$WORK/generated" "$runner" "$inc" <<'PY'
import os, shutil, sys
gen, runner, inc = sys.argv[1:]
heads = ("ps2_recompiled_functions.h", "ps2_recompiled_stubs.h")
n = 0
for name in sorted(os.listdir(gen)):
    if not (name.endswith(".cpp") or name in heads):
        continue
    src, dst = os.path.join(gen, name), os.path.join(inc if name in heads else runner, name)
    with open(src, "rb") as f:
        data = f.read()
    try:
        with open(dst, "rb") as f:
            same = f.read() == data
    except FileNotFoundError:
        same = False
    if not same:
        shutil.copyfile(src, dst)
        n += 1
print(n)
PY
    )
    # Remove function files the recompiler no longer writes (only names it makes itself: <function>_0x<address>.cpp).
    local stale=0 name
    for f in "$runner"/*_0x*.cpp; do
        name="${f##*/}"
        [[ "$name" =~ _0x[0-9a-f]+\.cpp$ ]] && [ ! -e "$WORK/generated/$name" ] && { rm -f "$f"; echo "removed old generated file: $name"; stale=$((stale + 1)); }
    done
    echo "$copied file(s) updated, $stale old file(s) removed"
}

vu1_aot() {
    # VU1 programs translated ahead of time (scripts/vu1_aot.py, list in config/vu1_aot_programs.txt).
    # Derived from SLUS_209.98, so generated here and never put into the patch; copied into the runtime
    # tree only when the content changed (it is #included by src/lib/vu/ps2_vu1_core.cpp).
    echo "--- VU1 ahead-of-time programs"
    mkdir -p "$WORK/generated-vu1" "$SRC/ps2xRuntime/src/lib/vu/generated"
    python3 -I "$HERE/scripts/vu1_aot.py" "$ELF" "$HERE/config/vu1_aot_programs.txt" "$WORK/generated-vu1"
    # Round 32: shard files + table. Copy only changed files (keeps timestamps, so unchanged shards are not
    # recompiled) and remove files the generator no longer writes (including the old single vu1_aot_programs.inc).
    local dst="$SRC/ps2xRuntime/src/lib/vu/generated" f
    for f in "$WORK/generated-vu1"/vu1_aot_*; do
        cmp -s "$f" "$dst/$(basename "$f")" || { cp "$f" "$dst/"; echo "updated: $dst/$(basename "$f")"; }
    done
    for f in "$dst"/vu1_aot_*; do
        [ -e "$WORK/generated-vu1/$(basename "$f")" ] || { rm -f "$f"; echo "removed: $f"; }
    done
}

runtime_flags() {
    # Compiler flags of the runtime library (v31): Steam Deck CPU (Zen 2), no fused multiply-add (the VU1 code must stay
    # bit-exact), plus PGO when the private training profile is there and this clang can read it. Sets RUNTIME_FLAGS.
    # B3_PORTABLE=1 = release-style build: any x86-64-v3 CPU (AVX2), never PGO.
    if [ "${B3_PORTABLE:-0}" = 1 ]; then
        RUNTIME_FLAGS="-march=x86-64-v3;-ffp-contract=off"
        echo "B3_PORTABLE=1: building for x86-64-v3 WITHOUT PGO (release style)"
        return
    fi
    RUNTIME_FLAGS="-march=znver2;-ffp-contract=off"
    if [ ! -s "$PGO_PROFILE" ]; then
        echo "NOTE: no PGO profile at $PGO_PROFILE"
        echo "      building WITHOUT PGO (znver2 only): same results, but slower than the PGO build (Practice uncapped ~84 vs ~92)."
    elif ! echo 'int f(int x) { return x + 1; }' | clang++ -x c++ -O3 "-fprofile-use=$PGO_PROFILE" -c -o /dev/null - >/dev/null 2>&1; then
        echo "NOTE: this compiler cannot use the PGO profile at $PGO_PROFILE (damaged, or made by another clang version)"
        echo "      building WITHOUT PGO (znver2 only): same results, but slower than the PGO build (Practice uncapped ~84 vs ~92)."
    else
        RUNTIME_FLAGS="-fprofile-use=$PGO_PROFILE;$RUNTIME_FLAGS"
        echo "PGO profile found: building with PGO + znver2 ($PGO_PROFILE)"
    fi
}

raylib_source() {
    # With the pinned tools: only raylib's 5.5 snapshot (about 15 MB). CMake would fetch its whole history (413 MB).
    [ -n "$TOOLCHAIN" ] || return 0
    local dir="$WORK/raylib-5.5"
    if [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" != "$RAYLIB_COMMIT" ]; then
        echo "downloading raylib 5.5"
        rm -rf "${dir:?}"
        git -c advice.detachedHead=false clone --quiet --depth 1 --branch 5.5 https://github.com/raysan5/raylib.git "$dir"
        [ "$(git -C "$dir" rev-parse HEAD)" = "$RAYLIB_COMMIT" ] || { echo "raylib 5.5 is not the expected version"; rm -rf "${dir:?}"; exit 1; }
    fi
    LINK_CMAKE+=(-DFETCHCONTENT_SOURCE_DIR_RAYLIB="$dir")
}

build() {
    vu1_aot
    stage "6/6 build the game (ps2EntryRunner)"
    runtime_flags
    raylib_source
    cmake -S "$SRC" -B "$SRC/out/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$CC_NAME" -DCMAKE_CXX_COMPILER="$CXX_NAME" \
        -DCMAKE_C_FLAGS_RELEASE="-O1 -DNDEBUG" -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" \
        "${LINK_CMAKE[@]}" \
        -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_BUILD_RUNTIME=ON \
        -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF \
        -DPS2X_ENABLE_FFMPEG=OFF -DPS2X_ENABLE_LTO=OFF -DPS2X_ENABLE_DEBUG_UI=OFF \
        -DPS2X_ENABLE_RUNNER_UNITY_BUILD=ON -DPS2X_RUNNER_UNITY_BUILD_BATCH_SIZE=32 \
        -DPS2X_ENABLE_RUNNER_PCH=ON -DPS2X_RUNTIME_ARCH="$RUNTIME_FLAGS" \
        -DPS2X_FUNCTION_LOG_TRACKER=OFF -DPS2X_RUNNER_HOT_LIST="$HERE/config/hot_functions.txt" -DPS2X_RUNNER_HOT_OPT=-O3 \
        -DPS2X_PCSX2_GS_DIR="$HERE/gs_pcsx2" -DPS2X_PCSX2_SRC="$PCSX2_SRC"
    # For the launcher's time estimate: how many of the big VU1 files (minutes each, the rest take seconds) are left to compile.
    # (ninja's dry run can't tell: the globs in CMakeLists.txt make it stop at "Re-running CMake".)
    local big=0 c o
    for c in "$SRC"/ps2xRuntime/src/lib/vu/generated/vu1_aot_shard_*.cpp; do
        o="$SRC/out/build/ps2xRuntime/CMakeFiles/ps2_runtime.dir/src/lib/vu/generated/${c##*/}.o"
        if [ ! -s "$o" ] || [ -n "$(find "$SRC/ps2xRuntime/src/lib/vu" "$SRC/ps2xRuntime/include" -type f -newer "$o" -print -quit)" ]; then big=$((big+1)); fi
    done
    echo "big files to compile: $big"
    time ninja -C "$SRC/out/build" -j"$JOBS" ps2EntryRunner
    local bin="$SRC/out/build/ps2xRuntime/ps2EntryRunner"
    # One-time backups: made only if no backup exists yet, so the first copy found
    # (the last cloud-built version) is kept and never overwritten by later builds.
    local f
    for f in ps2EntryRunner run.sh; do
        [ -n "$TOOLCHAIN" ] && break   # player installs: no second 0.5 GB copy
        if [ -f "$B3_TEST/$f" ] && [ ! -f "$B3_TEST/$f.backup" ]; then
            cp -p "$B3_TEST/$f" "$B3_TEST/$f.backup"
            echo "backed up: $B3_TEST/$f.backup"
        fi
    done
    cp "$bin" "$B3_TEST/ps2EntryRunner.new"
    if command -v strip >/dev/null; then strip --strip-unneeded "$B3_TEST/ps2EntryRunner.new"; else echo "no strip here: keeping the debug names"; fi
    mv -f "$B3_TEST/ps2EntryRunner.new" "$B3_TEST/ps2EntryRunner"
    echo "installed: $B3_TEST/ps2EntryRunner ($(stat -c %s "$B3_TEST/ps2EntryRunner") bytes)"
    # Shaders for the GPU renderer (PS2X_GS=pcsx2): PCSX2's GPL-3.0+ resources, read at run time.
    mkdir -p "$B3_TEST/pcsx2-resources"
    cp -rT "$PCSX2_SRC/bin/resources/shaders" "$B3_TEST/pcsx2-resources/shaders"
    echo "installed: $B3_TEST/pcsx2-resources/shaders"
    cp "$HERE/package/run.sh" "$B3_TEST/run.sh"
    cp "$HERE/package/run-cpu.sh" "$B3_TEST/run-cpu.sh"
    chmod +x "$B3_TEST/run-cpu.sh"
    chmod +x "$B3_TEST/run.sh"
    echo "installed: $B3_TEST/run.sh"
    echo "run it from SteamOS or the container with: cd $B3_TEST && ./run.sh"
}

case "$ONLY" in
    build) pcsx2_source; build ;;
    all)   check_elf; packages; source_tree; pcsx2_source; recompiler; generate; install_generated; build ;;
    *)     echo "usage: $0 [all|build]"; exit 1 ;;
esac
