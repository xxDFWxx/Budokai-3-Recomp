#!/bin/bash
# Budokai 3 recomp test launcher.
# Runs the recompiled game against the disc files in ./disc and saves the
# output to budokai3-log.txt (capped at 20 MB so a stuck loop can't fill the drive).
cd "$(dirname "$0")" || exit 1
DIR="$(pwd)"
BUILD_VERSION="v31 (v30 + more native VU1 passes incl. first batches, two exactness fixes, PGO + znver2 build)"
ELF="$DIR/disc/SLUS_209.98"
LOG="${B3_LOG:-$DIR/budokai3-log.txt}"
# Keep the logs of the last 5 runs (budokai3-log.txt = newest, then .1 ... .4).
for i in 3 2 1; do [ -f "$LOG.$i" ] && mv -f "$LOG.$i" "$LOG.$((i+1))"; done
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.1"

# Renderer: GPU (PCSX2's GS on the Deck's GPU) by default; run-cpu.sh sets PS2X_GS=cpu for the old CPU renderer.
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
    echo "Can't find $ELF - extract the whole ISO into the 'disc' folder first."
    exit 1
fi
if [ ! -d "$DIR/disc/MODULES" ]; then
    echo "Warning: no MODULES folder (capital letters) in disc/ - check the extraction."
fi
chmod +x "$DIR/ps2EntryRunner"
# Diagnostics for this test build: a speed line every 5 s, and a line whenever the buttons change.
export PS2X_PERF_REPORT=1
export PS2X_PAD_TRACE=1
# Budokai 3 frame-pacing variables, logged every 30 s and when the game stops drawing.
export PS2X_WATCH="0x428068:1,0x42806c:1,0x428064:1,0x428038:4,0x428034:4,0x428058:4,0x42802c:4,0x428030:4,0x428048:4,0x428130:4,0x428134:4,0x436084:2,0x436090:2,0x428070:4,0x436041:1,0x436050:4,0x10009000:4,0x10009010:4,0x10009020:4,0x10009030:4,0x10003c00:4,0x1000e000:4,0x1000e010:4,0x1000a000:4"
# DMA interrupt trace (only prints if something unusual happens).
export PS2X_DMAC_TRACE=1
# VU1 thread (v24): on by default (3 = stage 3, overlap); PS2X_VU1_THREAD=0 ./run.sh = v23 behaviour.
export PS2X_VU1_THREAD="${PS2X_VU1_THREAD:-3}"
# Native VU1 passes (v27, v28 adds the stage program): outline, cel shading and stage loops done in plain C++ (exact). On by default; PS2X_VU1_NATIVE=0 ./run.sh = v26.
export PS2X_VU1_NATIVE="${PS2X_VU1_NATIVE:-1}"
# Shader cache (v25): PCSX2 keeps compiled GPU shaders in ./pcsx2-cache (faster second start);
# PS2X_GS_SHADER_CACHE=0 ./run.sh turns it off.
# Deck controller (v32 candidate): 1 = on (the Deck's own controller, or Steam's virtual gamepad when started from Steam),
# with the keyboard still working; PS2X_DECK_PAD=0 ./run.sh = keyboard only, as before.
export PS2X_DECK_PAD="${PS2X_DECK_PAD:-1}"
# Movies (v32 candidate): 1 = the game's own decoder; PS2X_MPEG=0 ./run.sh = black picture, as before.
export PS2X_MPEG="${PS2X_MPEG:-1}"
export PS2X_VU1_STATS=1   # VU1 time every 5 s ([vu1] lines); PS2X_VU1_REFERENCE=1 = exact interpreter only
# VIF1 DMA trace: keeps the last 256 graphics-DMA events in memory, printed only with a freeze report.
export PS2X_VIF1_TRACE=1
echo "== Starting. Close the game window (or press Ctrl+C here) to stop."
echo "== Deck controller: A = Cross, B = Circle, X = Square, Y = Triangle, L1/R1/L2/R2, sticks, D-pad,"
echo "==   menu button (right) = Start, view button (left) = Select. Click the game window first."
echo "== Controls (keyboard / Steam + X on-screen keyboard): Enter = Start, X = Cross, C = Circle,"
echo "==   Z = Square, V = Triangle, arrow keys = move. Click the game window first so it gets the keys."
echo "== The opening movie can be skipped with Start (Enter)."
echo "== At the title screen press Enter again."
{ echo "build: $BUILD_VERSION, program size $(stat -c %s "$DIR/ps2EntryRunner") bytes"; echo "renderer: $RENDERER"; ldd --version | head -1; "$DIR/ps2EntryRunner" "$ELF"; } 2>&1 | { head -c 20000000; cat > /dev/null; } > "$LOG"
echo "== Finished. Log saved to: $LOG ($(du -h "$LOG" | cut -f1))"
