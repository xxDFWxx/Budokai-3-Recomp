#!/bin/bash
# Budokai 3 recomp: starts the game.
# Runs the recompiled game against the disc files in ./disc (or where disc-location.txt says) and saves the output to budokai3-log.txt
# (capped at 20 MB so a stuck loop can't fill the drive). Picture settings: settings.txt in this folder.
# For a bug report, start it once with  B3_DEBUG=1 ./run.sh  and attach budokai3-log.txt (see below).
cd "$(dirname "$0")" || exit 1
DIR="$(pwd)"
BUILD_VERSION="release-style build (x86-64-v3, no PGO)"
PKG_VERSION="$(sed -n 's/^version=//p' "$DIR/.installed" 2>/dev/null)"
[ -n "$PKG_VERSION" ] && BUILD_VERSION="$BUILD_VERSION, package $PKG_VERSION"
ELF="$DIR/disc/SLUS_209.98"
LOG="${B3_LOG:-$DIR/budokai3-log.txt}"
# Keep the logs of the last 5 runs (budokai3-log.txt = newest, then .1 ... .4).
for i in 3 2 1; do [ -f "$LOG.$i" ] && mv -f "$LOG.$i" "$LOG.$((i+1))"; done
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.1"

# Renderer: GPU (PCSX2's GS on the GPU) by default; run-cpu.sh sets PS2X_GS=cpu for the old CPU renderer.
export PS2X_GS="${PS2X_GS:-pcsx2}"
if [ "$PS2X_GS" = "pcsx2" ] && [ ! -d "$DIR/pcsx2-resources/shaders/opengl" ]; then
    echo "== pcsx2-resources/shaders missing next to ps2EntryRunner: falling back to the CPU renderer."
    export PS2X_GS=cpu
fi
if [ "$PS2X_GS" = "pcsx2" ]; then RENDERER="GPU (PCSX2's GS, OpenGL; default)"; else RENDERER="CPU (old renderer)"; fi
echo "== build: $BUILD_VERSION, program size $(stat -c %s "$DIR/ps2EntryRunner") bytes"
echo "== renderer: $RENDERER"
echo "== glibc on this machine: $(ldd --version | head -1)"
if [ ! -f "$ELF" ]; then
    echo "Can't find $ELF - run the setup again (it extracts your ISO into the 'disc' folder)."
    exit 1
fi
# Beta 3 "game files": the disc files may be on an SD card or another drive (the launcher's Settings > Game files).
# disc-location.txt says where; the saves stay in ./disc/mc0 and mc1 either way.
DISCDATA="$DIR/disc"
if [ -f "$DIR/disc-location.txt" ]; then
    DISCDATA="$(head -n1 "$DIR/disc-location.txt")"
    if [ ! -f "$DISCDATA/SYSTEM.CNF" ]; then
        echo "Can't find the disc files in $DISCDATA. If they are on an SD card, put it back in and start again."
        echo "(Or choose internal storage in the launcher's Settings > Game files.) Your saves are safe in $DIR/disc."
        { echo "Can't find the disc files in $DISCDATA (is the SD card in?). Saves are in $DIR/disc."; } > "$LOG"
        exit 1
    fi
    export PS2X_DISC_DIR="$DISCDATA"
    echo "== disc files: $DISCDATA"
fi
if [ ! -d "$DISCDATA/MODULES" ]; then
    echo "Warning: no MODULES folder (capital letters) in $DISCDATA - check the extraction."
fi
chmod +x "$DIR/ps2EntryRunner"

# Speed line every 5 s in the log, plus the freeze detector (it reports if the game stops drawing).
# The graphics crash recorder is on inside the program (PS2X_GS_CRASH_RECORD=0 ./run.sh = off).
export PS2X_PERF_REPORT=1
# VU1 thread: on (3 = overlap); PS2X_VU1_THREAD=0 ./run.sh = off (slower).
export PS2X_VU1_THREAD="${PS2X_VU1_THREAD:-3}"
# Native VU1 passes (outline, cel shading, stage loops in plain C++, exact): on; PS2X_VU1_NATIVE=0 ./run.sh = off (slower).
export PS2X_VU1_NATIVE="${PS2X_VU1_NATIVE:-1}"
# Controller: the Deck's own controller, or Steam's virtual gamepad when started from Steam; the keyboard still works.
# PS2X_DECK_PAD=0 ./run.sh = keyboard only.
export PS2X_DECK_PAD="${PS2X_DECK_PAD:-1}"
# Movies with the game's own decoder; PS2X_MPEG=0 ./run.sh = black picture during movies.
export PS2X_MPEG="${PS2X_MPEG:-1}"
# Shader cache: PCSX2 keeps compiled GPU shaders in ./pcsx2-cache (faster second start); PS2X_GS_SHADER_CACHE=0 = off.

# Bug-report mode (B3_DEBUG=1 ./run.sh): extra lines that help find the cause of a freeze or a wrong picture.
# Off by default because they fill the log (a line on every button press, game variables every 30 s) and cost a little speed.
#   PS2X_PAD_TRACE   button presses, to match a report ("it froze when I pressed Start") to the log
#   PS2X_WATCH       the game's frame-pacing variables every 30 s and at a freeze
#   PS2X_DMAC_TRACE  unusual DMA interrupts
#   PS2X_VIF1_TRACE  the last 256 graphics-DMA events, printed with a freeze report
#   PS2X_VU1_STATS   VU1 time every 5 s (speed reports)
# (the PS2X_WATCH line stays unindented: the test scripts read the address list from it)
if [ "${B3_DEBUG:-0}" = 1 ]; then
    echo "== bug-report mode: extra diagnostics in the log"
    export PS2X_PAD_TRACE=1 PS2X_DMAC_TRACE=1 PS2X_VIF1_TRACE=1 PS2X_VU1_STATS=1
export PS2X_WATCH="0x428068:1,0x42806c:1,0x428064:1,0x428038:4,0x428034:4,0x428058:4,0x42802c:4,0x428030:4,0x428048:4,0x428130:4,0x428134:4,0x436084:2,0x436090:2,0x428070:4,0x436041:1,0x436050:4,0x10009000:4,0x10009010:4,0x10009020:4,0x10009030:4,0x10003c00:4,0x1000e000:4,0x1000e010:4,0x1000a000:4"
fi

echo "== Starting. Close the game window (or press Ctrl+C here) to stop."
echo "== Deck controller: A = Cross, B = Circle, X = Square, Y = Triangle, L1/R1/L2/R2, sticks, D-pad,"
echo "==   menu button (right) = Start, view button (left) = Select. Click the game window first."
echo "== Keyboard: Enter = Start, X = Cross, C = Circle, Z = Square, V = Triangle, arrow keys = move."
echo "== The opening movie can be skipped with Start (Enter)."
{ echo "build: $BUILD_VERSION, program size $(stat -c %s "$DIR/ps2EntryRunner") bytes"; echo "renderer: $RENDERER"; ldd --version | head -1; "$DIR/ps2EntryRunner" "$ELF"; } 2>&1 | { head -c 20000000; cat > /dev/null; } > "$LOG"
echo "== Finished. Log saved to: $LOG ($(du -h "$LOG" | cut -f1))"
