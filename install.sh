#!/bin/bash
# Budokai 3 recomp: player installer (alpha). Tested on a Steam Deck from a clean folder (2026-12-23); first run in a brand-new distrobox still to do.
#
# What it does, in order:
#   1. checks this machine: Linux, x86-64 CPU with AVX2 (x86-64-v3), Ubuntu 24.04 (on SteamOS: a distrobox), free disk, memory
#   2. finds your game: a Budokai 3 ISO (USA Greatest Hits) or an already extracted disc folder, and checks SLUS_209.98 by checksum
#   3. extracts the ISO into game/disc (only if needed; your ISO is never changed)
#   4. backs up your memory cards if the game was installed before
#   5. builds the game on this machine from your own disc (setup.sh: downloads PS2Recomp and PCSX2's renderer at fixed versions,
#      applies our patches, translates the game, compiles) - about 60-90 minutes on a Steam Deck
#   6. asks two picture questions once (widescreen, resolution) and writes game/settings.txt
#   7. installs it into game/ and, if you want, adds a menu entry you can add to Steam
#
# Usage:   ./install.sh [path to your .iso or extracted disc folder]
#          ./install.sh --settings     (only asks the two picture questions again; no build)
#          ./install.sh --help
# Nothing from the game is in this package. Everything taken from the game is made here, from your disc.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
# In the package install.sh sits next to setup.sh; in the development tree it is in player/.
if [ -f "$HERE/setup.sh" ]; then PKG="$HERE"; elif [ -f "$HERE/../setup.sh" ]; then PKG="$(cd "$HERE/.." && pwd)"; else
    echo "ERROR: setup.sh not found next to install.sh. Unpack the whole package and run install.sh from its folder."; exit 1; fi
GAME="${B3_GAME_DIR:-$PKG/game}"
DISC="$GAME/disc"
WORK="$PKG/work"
LOG="$PKG/install-log.txt"
STATE="$GAME/.installed"
NEED_GB=10            # work/ ~4 GB + disc 2.4 GB + game program 0.5 GB + room for the compiler
STEPS=7
ELF_SHA256_GH=6056c2ebc55b6452acc2cc95164a11a4bf7238f095e212f1c47ba4459f7d4379
ELF_SHA256_DELUXE=b3de2d5e17b2374abcc2a61a430752edf862544ad6dad081bba7abd3d96dd81a   # only with B3_ALLOW_DELUXE=1 (maintainer's own use)

# ---------------------------------------------------------------- output helpers
exec > >(tee -a "$LOG") 2>&1
T0=$(date +%s); N=0
# B3_ENGINE=1 (set by the launcher): also print machine-readable @@B3 lines (launcher/README.md, "Engine protocol").
step() { N=$((N + 1)); echo; [ "${B3_ENGINE:-0}" = 1 ] && echo "@@B3 STEP $N $STEPS ${*%%(*}"
         echo "[$N/$STEPS] $*   ($(date +%H:%M), $(( ($(date +%s) - T0) / 60 )) min so far)"; }
info() { echo "      $*"; }
die()  { # die "what went wrong" "what to do" ...
    # to stderr: die is also called inside $(check_elf ...), where stdout would swallow the message
    { echo; [ "${B3_ENGINE:-0}" = 1 ] && { echo "@@B3 ERROR $1"; for l in "${@:2}"; do echo "@@B3 HINT $l"; done; }
      echo "ERROR: $1"; shift; for l in "$@"; do echo "  -> $l"; done
      echo "  The full log is in $LOG. Nothing was deleted."; } >&2; exit 1; }
ask()  { # ask "question" -> 0 for yes (default no); B3_YES=1 answers yes
    [ "${B3_YES:-0}" = 1 ] && return 0; local a; read -r -p "      $1 [y/N] " a || return 1; [[ "$a" =~ ^[Yy] ]]; }

# ---------------------------------------------------------------- picture settings (step 6, or ./install.sh --settings)
# The game reads game/settings.txt at start-up. A Steam launch option overrides it, e.g.  PS2X_WIDESCREEN=16:9 %command%
choose() { # choose "question" default choice1 choice2 ... -> prints the chosen value (B3_YES=1 or no terminal: the default)
    local q=$1 def=$2; shift 2; local i=1 a
    if [ "${B3_YES:-0}" = 1 ] || [ ! -t 0 ]; then echo "$def"; return; fi
    echo "      $q" >&2
    for c in "$@"; do echo "        $i) ${c#*|}" >&2; i=$((i + 1)); done
    while :; do read -r -p "      Number [default: the first]: " a >&2 || a=""; [ -z "$a" ] && a=1
        if [[ "$a" =~ ^[0-9]+$ ]] && [ "$a" -ge 1 ] && [ "$a" -le $# ]; then local pick=${!a}; echo "${pick%%|*}"; return; fi
        echo "      Please type a number from 1 to $#." >&2; done; }
picture_settings() { # picture_settings [force]
    local f="$GAME/settings.txt"
    if [ -f "$f" ] && [ "${1:-}" != force ]; then
        info "picture settings kept: $(grep -E '^(widescreen|upscale)' "$f" | tr '\n' ' ')(change them: ./install.sh --settings)"; return; fi
    local ws up
    ws=$(choose "Picture shape?" 4:3 "4:3|4:3, like the original game (default)" "16:10|16:10, fills the Steam Deck screen (camera widened)" \
        "16:9|16:9, fills most TVs and monitors (camera widened)" "auto|auto, follows the game window's shape")
    up=$(choose "Resolution?" 1 "1|1x, the PS2's own resolution (default, fastest)" "2|2x, sharper (full speed on a Steam Deck)" \
        "3|3x, sharpest (on a Steam Deck heavy stages may dip slightly)")
    mkdir -p "$GAME"
    [ -f "$f" ] && cp "$f" "$f.old"
    { echo "# Budokai 3 recomp settings, written by install.sh on $(date '+%Y-%m-%d %H:%M'). Change with: ./install.sh --settings"
      echo "# or edit this file. A Steam launch option wins over this file, e.g.  PS2X_WIDESCREEN=16:9 %command%  or  PS2X_GS_UPSCALE=2 %command%"
      echo "# Wide shapes widen the camera; movies stay 4:3 with side bars; health bars, text and menus are stretched sideways for now (known issue)."
      echo "widescreen = $ws    # 4:3 (original), 16:10 (Steam Deck screen), 16:9 (most TVs/monitors), auto (follows the window)"
      echo "upscale = $up    # 1 (PS2 resolution), 2, 3 (sharper)"; } > "$f"
    info "picture settings written to $f: widescreen $ws, resolution ${up}x"; }

case "${1:-}" in
    -h|--help) sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    --settings) echo "== Budokai 3 recomp: picture settings"; picture_settings force; exit 0 ;;
esac
echo "== Budokai 3 recomp installer, $(date '+%Y-%m-%d %H:%M'), package $PKG"

# ---------------------------------------------------------------- 1. machine checks
step "Checking this machine"
[ "$(uname -s)" = Linux ] || die "this installer runs on Linux only." "On a Steam Deck: Desktop Mode, then a distrobox (see README)."
[ "$(uname -m)" = x86_64 ] || die "this CPU is $(uname -m); the game needs a 64-bit x86 CPU (x86-64)."
flags=$(grep -m1 '^flags' /proc/cpuinfo || true)
for f in avx2 bmi2 fma movbe; do
    [[ " $flags " == *" $f "* ]] || die "the CPU has no $f: the game is built for x86-64-v3 CPUs (Intel Haswell 2013 / AMD Zen or newer)."
done
info "CPU ok: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ *//')"
. /etc/os-release 2>/dev/null || true
if [ "${ID:-}" = steamos ] || { [ "${ID:-}" != ubuntu ] && [ -z "${B3_ANY_DISTRO:-}" ]; }; then
    die "this needs Ubuntu 24.04 (found: ${PRETTY_NAME:-unknown})." \
        "On SteamOS: open Konsole and run   distrobox create -n b3 -i ubuntu:24.04   then   distrobox enter b3" \
        "and start ./install.sh again inside it. The finished game runs on SteamOS itself."
fi
[ "${VERSION_ID:-}" = 24.04 ] || info "NOTE: tested on Ubuntu 24.04; this is ${PRETTY_NAME:-unknown}. Continuing."
command -v sudo >/dev/null && command -v apt-get >/dev/null || die "sudo and apt-get are needed to install the build tools."
# A brand-new Ubuntu distrobox has no git (checked 2026-12-23); python3, needed to extract the ISO in step 3, is checked too.
# setup.sh installs the rest of the build tools later.
early=(); for c in python3 git; do command -v "$c" >/dev/null || early+=("$c"); done
if [ ${#early[@]} -gt 0 ]; then
    info "installing ${early[*]} first (sudo; in a distrobox it does not ask for a password)"
    sudo apt-get update -qq && sudo apt-get install -y -qq "${early[@]}" \
        || die "could not install ${early[*]}." "Check the internet connection, then run ./install.sh again."
fi
mkdir -p "$GAME"
free_gb=$(df -P -BG "$PKG" | awk 'NR==2 {gsub("G","",$4); print $4}')
[ "$free_gb" -ge "$NEED_GB" ] || die "only ${free_gb} GB free on the drive with $PKG; the build needs about $NEED_GB GB." \
    "Free some space, or move the package to a bigger drive (an SD card works, but building is slower there)."
info "disk ok: ${free_gb} GB free (needs about $NEED_GB GB)"
mem_gb=$(awk '/MemAvailable/ {print int($2 / 1048576)}' /proc/meminfo); cpus=$(nproc)
jobs=$(( mem_gb * 2 / 3 )); [ "$jobs" -gt "$cpus" ] && jobs=$cpus; [ "$jobs" -gt 4 ] && jobs=4; [ "$jobs" -lt 1 ] && jobs=1
[ "$mem_gb" -ge 3 ] || die "only ${mem_gb} GB of memory free; compiling needs at least 3 GB. Close other programs (browsers, games) and try again."
JOBS="${JOBS:-$jobs}"
info "memory ok: ${mem_gb} GB free, $JOBS compile jobs at once (each needs up to 1.5 GB)"

# ---------------------------------------------------------------- 2. find the game
step "Finding your game disc"
src="${1:-}"
if [ -z "$src" ]; then  # look for an ISO in the package folder and its parent, or a disc folder already in place
    if [ -f "$DISC/SLUS_209.98" ]; then src="$DISC"
    else
        mapfile -t isos < <(find "$PKG" "$PKG/.." -maxdepth 1 -iname '*.iso' -type f 2>/dev/null | sort -u)
        [ ${#isos[@]} -eq 0 ] && die "no game found." \
            "Put your Budokai 3 ISO (USA, made from your own disc) in $PKG, or run: ./install.sh /path/to/your.iso" \
            "An extracted disc folder (with SLUS_209.98 in it) works too: ./install.sh /path/to/folder"
        [ ${#isos[@]} -gt 1 ] && die "more than one ISO found: ${isos[*]}" "Say which one: ./install.sh /path/to/your.iso"
        src="${isos[0]}"
    fi
fi
[ -e "$src" ] || die "not found: $src"
src="$(cd "$(dirname "$src")" && pwd)/$(basename "$src")"
check_elf() {  # check_elf FILE -> prints edition, or dies
    local sha; sha=$(sha256sum "$1" | cut -d' ' -f1)
    case "$sha" in
        "$ELF_SHA256_GH") echo "Greatest Hits (USA)" ;;
        "$ELF_SHA256_DELUXE") [ "${B3_ALLOW_DELUXE:-0}" = 1 ] || unsupported "$sha"; echo "Deluxe Edition Beta 1 mod" ;;
        *) unsupported "$sha" ;;
    esac
}
unsupported() {
    die "this is not a supported Budokai 3 version (SLUS_209.98 checksum $1)." \
        "Supported: the USA Greatest Hits release, SLUS-20998." \
        "PAL and Japanese versions, and mods, do not work with this build."
}

# ---------------------------------------------------------------- 3. extract or copy into game/disc
step "Preparing game/disc"
have_disc=0; [ -f "$DISC/SLUS_209.98" ] && have_disc=1
if [ -d "$src" ]; then
    [ -f "$src/SLUS_209.98" ] || die "$src has no SLUS_209.98." "Give the folder that holds SLUS_209.98, SYSTEM.CNF, MODULES and USR."
    edition=$(check_elf "$src/SLUS_209.98")
    if [ "$src" != "$DISC" ]; then
        [ $have_disc = 1 ] && die "game/disc already holds a game." "To use another disc: move game/disc away first (keep game/disc/mc0 and mc1: your saves)."
        info "copying $src to game/disc (about 2.4 GB)"
        mkdir -p "$DISC"; cp -r "$src"/. "$DISC"/
    fi
elif [ -f "$src" ]; then
    case "${src,,}" in *.iso) ;; *) die "$src is not an .iso file or a folder." ;; esac
    iso_mb=$(( $(stat -c %s "$src") / 1048576 ))
    [ "$iso_mb" -gt 1500 ] || die "$src is only $iso_mb MB; a Budokai 3 ISO is about 2.3-4.3 GB. Is the copy complete?"
    if [ $have_disc = 1 ]; then info "game/disc already extracted: keeping it"
    else
        info "extracting $(basename "$src") ($iso_mb MB) into game/disc; your ISO is only read"
        tmp="$GAME/disc.partial"; rm -rf "${tmp:?}"
        python3 -I "$PKG/scripts/iso_extract.py" "$src" "$tmp" || die "could not read the ISO." "Is it a PS2 DVD image (ISO 9660)? BIN/CUE, CHD and CSO are not supported: convert to ISO first."
        [ -f "$tmp/SLUS_209.98" ] || { rm -rf "${tmp:?}"; die "the ISO has no SLUS_209.98: it is not Budokai 3 (USA)."; }
        mv "$tmp" "$DISC"
    fi
fi
edition=$(check_elf "$DISC/SLUS_209.98")
for p in SYSTEM.CNF MODULES USR; do [ -e "$DISC/$p" ] || die "game/disc/$p is missing: the extraction is incomplete." "Move game/disc away (keep mc0/mc1) and run the installer again."; done
mkdir -p "$DISC/mc0" "$DISC/mc1"
info "game: $edition, files in $DISC"

# ---------------------------------------------------------------- 4. saves and updates
step "Checking for an earlier install"
pkg_version=$(cat "$PKG/VERSION" 2>/dev/null || echo dev)
patch_sum=$(sha256sum "$PKG/patches/all-runtime-changes.diff" | cut -c1-16)
if [ -f "$STATE" ]; then
    old_version=$(sed -n 's/^version=//p' "$STATE"); info "installed before: version $old_version (this package: $pkg_version)"
    if [ -n "$(ls -A "$DISC/mc0" "$DISC/mc1" 2>/dev/null)" ]; then
        b="$PKG/backups/saves-$(date +%Y-%m-%d_%H%M)"; mkdir -p "$b"; cp -a "$DISC/mc0" "$DISC/mc1" "$b"/
        diff -r "$DISC/mc0" "$b/mc0" >/dev/null && diff -r "$DISC/mc1" "$b/mc1" >/dev/null || die "the save backup in $b does not match." "Check the drive; nothing else was changed."
        info "saves backed up to $b"
    fi
    # setup.sh cannot apply a newer patch over an older one: take the old one off first, using the copy kept at the last install.
    src_tree="$WORK/PS2Recomp"
    if [ -d "$src_tree/.git" ] && ! git -C "$src_tree" apply --reverse --check "$PKG/patches/all-runtime-changes.diff" 2>/dev/null; then
        if [ -f "$WORK/applied-runtime-changes.diff" ] && git -C "$src_tree" apply --reverse --check "$WORK/applied-runtime-changes.diff" 2>/dev/null; then
            git -C "$src_tree" apply --reverse "$WORK/applied-runtime-changes.diff"; info "old patches taken off (update)"
        else
            info "the downloaded PS2Recomp copy in work/PS2Recomp has changes this installer cannot undo."
            ask "Delete work/PS2Recomp and work/tools-build and download them again? (your game and saves are not touched; the build takes longer)" \
                || die "update stopped." "Delete $WORK/PS2Recomp yourself, or run the installer again and answer y."
            rm -rf "${WORK:?}/PS2Recomp" "${WORK:?}/tools-build" "${WORK:?}/tools-build.ok"
        fi
    fi
else
    info "first install"
fi

# ---------------------------------------------------------------- 5. build (setup.sh installs missing build tools with apt first)
step "Building the game from your disc (60-90 min on a Steam Deck; sudo may ask for your password once; progress [done/total] below)"
export B3_PORTABLE=1 B3_ELF="$DISC/SLUS_209.98" B3_TEST="$GAME" JOBS
"$PKG/setup.sh" all || die "the build failed (see the last lines above)." \
    "Most common: no internet (downloads from github.com), a full disk, or too little memory (try: JOBS=1 ./install.sh)." \
    "Run ./install.sh again: finished parts are kept and skipped."
cp "$PKG/patches/all-runtime-changes.diff" "$WORK/applied-runtime-changes.diff"
[ -x "$GAME/ps2EntryRunner" ] && [ -x "$GAME/run.sh" ] || die "the build finished but game/ps2EntryRunner or game/run.sh is missing."
printf 'version=%s\npatch=%s\nedition=%s\ndate=%s\n' "$pkg_version" "$patch_sum" "$edition" "$(date '+%Y-%m-%d %H:%M')" > "$STATE"

# ---------------------------------------------------------------- 6. picture settings
step "Picture settings"
picture_settings

# ---------------------------------------------------------------- 7. shortcut
step "Menu entry and Steam"
desk="$HOME/.local/share/applications/budokai3-recomp.desktop"
if [ "${B3_ENGINE:-0}" = 1 ]; then info "the launcher adds the Steam shortcut itself"
elif ask "Add a menu entry (so you can add the game to Steam)?"; then
    mkdir -p "$(dirname "$desk")"
    printf '[Desktop Entry]\nType=Application\nName=Budokai 3 (recomp)\nComment=Dragon Ball Z Budokai 3, built from your own disc\nExec="%s"\nPath=%s\nTerminal=false\nCategories=Game;\n' \
        "$GAME/run.sh" "$GAME" > "$desk"
    info "menu entry written: $desk"
    info "To add it to Steam (Desktop Mode): 1. open Steam  2. Games > Add a Non-Steam Game to My Library"
    info "  3. tick 'Budokai 3 (recomp)'  4. Add Selected Programs. It then shows up in Game Mode too."
else info "skipped. Start the game with: $GAME/run.sh"; fi

info "writing everything to the drive (sync; can take a minute after a big install)"
sync
echo; echo "== Done in $(( ($(date +%s) - T0) / 60 )) min. Start the game with: $GAME/run.sh (on SteamOS itself, outside the distrobox)."
echo "   Your saves are in $DISC/mc0. Log of this install: $LOG"
[ "${B3_ENGINE:-0}" = 1 ] && echo "@@B3 DONE"
exit 0
