#!/bin/bash
# Budokai 3 (Recomp): builds the game from your own disc on plain SteamOS or another Linux PC. No root, no container.
# The launcher runs this for you; it also works in a terminal.
#
# What it does, in order:
#   1. checks this machine: Linux, x86-64 CPU with AVX2, the few system programs it needs, free disk, memory
#   2. finds your game: a Budokai 3 ISO (USA Greatest Hits) or an already extracted disc folder, and checks SLUS_209.98 by checksum
#   3. extracts the ISO into game/disc (only if needed; your ISO is never changed)
#   4. after an earlier install: backs up your memory cards, and takes the old version's patches off
#   5. builds the game: downloads the build tools, PS2Recomp and PCSX2's renderer (fixed versions, tools checked by sha256), applies
#      our patches, translates the game, compiles - about 60-90 minutes on a Steam Deck
#   6. writes game/settings.txt if there is none (the launcher asks the picture questions)
#   7. prepares the graphics: a hidden, silent one-minute run, so the first real start stutters less
#
# Usage:   ./install-engine.sh [path to your .iso or extracted disc folder]
# Everything it makes goes into the data folder (~/.local/share/budokai3-recomp), never into this program folder:
#   game/ (the built game, disc files, saves, settings), work/ (build files), save-backups/, logs/
# Environment: B3_DATA_DIR another data folder; B3_GAME_DIR another game folder; B3_WORK another build folder; JOBS compile jobs;
#   B3_DISC_DIR where the disc files should be (Beta 3 "game files"; the launcher sets it; "" = game/disc; unset = leave them where they are);
#   B3_ENGINE=1 (the launcher) also prints @@B3 lines (launcher/README.md, "Engine protocol"); B3_NO_WARMUP=1 skips step 7.
# Nothing from the game is in this package. Everything taken from the game is made here, from your disc.
set -euo pipefail
unset LD_PRELOAD LD_LIBRARY_PATH   # Steam sets these for what it starts; they must not reach the compiler

PKG="$(cd "$(dirname "$0")" && pwd)"
case "${1:-}" in -h|--help) sed -n '2,21p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;; esac
DATA="${B3_DATA_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/budokai3-recomp}"
GAME="${B3_GAME_DIR:-$DATA/game}"
WORK="${B3_WORK:-$DATA/work}"
DISC="$GAME/disc"     # always internal: the saves (mc0, mc1) and a copy of SLUS_209.98 (the build and run.sh read it) live here
STATE="$GAME/.installed"
# Beta 3 "game files": the disc files themselves (2.4 GB) may be on another drive, such as an SD card. disc-location.txt in the
# game folder says where they are now; without it they are in game/disc. B3_DISC_DIR says where they should go. Saves never move.
LOCFILE="$GAME/disc-location.txt"
DISCDATA="$DISC"; [ -f "$LOCFILE" ] && DISCDATA="$(head -n1 "$LOCFILE")"
if [ -n "${B3_DISC_DIR+set}" ]; then WANT="${B3_DISC_DIR:-$DISC}"; else WANT="$DISCDATA"; fi
[ "$WANT" = "$DISC" ] || case "$(basename "$WANT")" in budokai3-recomp-disc) ;; *) echo "ERROR: B3_DISC_DIR must end in /budokai3-recomp-disc (got $WANT)." >&2; exit 1 ;; esac
NEED_MB=12000         # everything together: disc files 2.4 GB, build files 7 GB, tools and their cache 1.3 GB, the game 0.5 GB
STEPS=7
ENGINE="${B3_ENGINE:-0}"
ELF_SHA256_GH=6056c2ebc55b6452acc2cc95164a11a4bf7238f095e212f1c47ba4459f7d4379
ELF_SHA256_DELUXE=b3de2d5e17b2374abcc2a61a430752edf862544ad6dad081bba7abd3d96dd81a   # only with B3_ALLOW_DELUXE=1 (maintainer's own use)

# ---------------------------------------------------------------- output helpers
mkdir -p "$DATA/logs" "$GAME" "$WORK"
if [ "$ENGINE" = 1 ]; then LOG="$DATA/logs"   # the launcher keeps the log
else LOG="$DATA/logs/install-$(date +%Y-%m-%d_%H%M%S).txt"; exec > >(tee -a "$LOG") 2>&1; fi
T0=$(date +%s); N=0
step() { N=$((N + 1)); echo; if [ "$ENGINE" = 1 ]; then echo "@@B3 STEP $N $STEPS ${*%% (*}"; fi
         echo "[$N/$STEPS] $*   ($(date +%H:%M), $(( ($(date +%s) - T0) / 60 )) min so far)"; }
info() { echo "      $*"; }
die()  { # die "what went wrong" "what to do" ...   (stderr: die is also called inside $(check_elf ...))
    { echo; if [ "$ENGINE" = 1 ]; then echo "@@B3 ERROR $1"; for l in "${@:2}"; do echo "@@B3 HINT $l"; done; fi
      echo "ERROR: $1"; for l in "${@:2}"; do echo "  -> $l"; done
      echo "  The full log is in $LOG. Your saves were not deleted."; } >&2; exit 1; }
echo "== Budokai 3 (Recomp) setup, $(date '+%Y-%m-%d %H:%M'), version $(cat "$PKG/VERSION" 2>/dev/null || echo dev)"
trap 'die "setup stopped unexpectedly (install-engine.sh line $LINENO)." "Try again: finished parts are kept. If it happens again, please report it with the log."' ERR
exec 9> "$WORK/.lock"; flock -n 9 || die "another install is already running." "Wait for it to finish, or restart the Deck if you can't find it."

# ---------------------------------------------------------------- 1. machine checks
step "Checking this machine"
[ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] || die "this is $(uname -s) on $(uname -m); the game needs 64-bit x86 Linux."
flags=" $(grep -m1 '^flags' /proc/cpuinfo | cut -d: -f2-) "
for f in avx2 bmi2 fma movbe; do
    [[ "$flags" == *" $f "* ]] || die "the CPU has no $f: the game needs an x86-64-v3 CPU (Intel Haswell 2013 / AMD Zen or newer)."
done
info "CPU ok: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ *//')"
. /etc/os-release 2>/dev/null || true; info "system: ${PRETTY_NAME:-unknown} ${VERSION_ID:-}"
miss=(); for c in git curl python3 tar zstd sha256sum cmp diff flock awk nm objcopy strip; do command -v "$c" >/dev/null || miss+=("$c"); done
[ ${#miss[@]} -eq 0 ] || die "missing system programs: ${miss[*]}." "SteamOS has them all; on another Linux, install them (objcopy and strip are in binutils) and try again."
mkdir -p "$DISC" "$WORK"
# Beta 2 "where to build": the build files may be on another drive (the launcher's Settings). They need a Linux
# filesystem: exFAT, FAT and NTFS can't store permissions or links, and the build would fail part-way.
work_fs=$(stat -f -c %T "$WORK" 2>/dev/null || echo unknown)
case "$work_fs" in
  exfat|msdos|vfat|fat|fuseblk|ntfs|ntfs3) die "the build folder ($WORK) is on a drive formatted as $work_fs, which can't hold build files." "Choose internal storage or a Linux-formatted drive in the launcher's Settings > Build files, then try again." ;;
esac
# Beta 3: the disc files' drive must be plugged in (never make an empty folder where a card should be) and Linux-formatted too.
if [ "$WANT" != "$DISC" ]; then
  # The folder above must be a drive's own mount folder: an empty folder left where a card was mounted is not good enough.
  want_root=$(dirname "$WANT")
  { [ -d "$want_root" ] && [ "$(stat -c %d "$want_root")" != "$(stat -c %d "$(dirname "$want_root")")" ]; } ||
    die "the drive for the game files ($want_root) isn't connected." "Put the SD card or drive back in, or choose internal storage in the launcher's Settings > Game files."
  mkdir -p "$WANT"
  want_fs=$(stat -f -c %T "$WANT" 2>/dev/null || echo unknown)
  case "$want_fs" in
    exfat|msdos|vfat|fat|fuseblk|ntfs|ntfs3) die "the game files' drive ($WANT) is formatted as $want_fs." "Choose internal storage or a Linux-formatted drive in the launcher's Settings > Game files." ;;
  esac
fi
need_left() { local n=$(( $1 - ${2:-0} )); [ "$n" -lt 2000 ] && n=2000; echo "$n"; }
free_mb_of() { df -P -BM "$1" | awk 'NR==2 {gsub("M","",$4); print $4}'; }
if [ "$WANT" != "$DISC" ] && [ "$(stat -c %d "$WANT")" != "$(stat -c %d "$GAME")" ]; then
  # Beta 3: the disc files on their own drive. Build files 8.3 GB, disc files 2.4 GB, the game 0.5 GB, each counted on its drive.
  declare -A need_on=() label_on=()
  add_need() { local d; d=$(stat -c %d "$1"); need_on[$d]=$(( ${need_on[$d]:-0} + $2 )); label_on[$d]="${label_on[$d]:+${label_on[$d]} and }$3"; }
  wused=$(du -smc "$WORK" | tail -1 | cut -f1); dused=$(du -smc "$WANT" | tail -1 | cut -f1)
  add_need "$WORK" "$(( 8300 - wused > 0 ? 8300 - wused : 0 ))" "the build files ($WORK)"
  add_need "$WANT" "$(( 2400 - dused > 0 ? 2400 - dused : 0 ))" "the disc files ($WANT)"
  add_need "$GAME" 500 "the game ($GAME)"
  for d in "${!need_on[@]}"; do
    p=$( [ "$(stat -c %d "$WORK")" = "$d" ] && echo "$WORK" || { [ "$(stat -c %d "$WANT")" = "$d" ] && echo "$WANT"; } || echo "$GAME")
    n=$(need_left "${need_on[$d]}"); f=$(free_mb_of "$p")
    [ "$f" -ge "$n" ] || die "not enough free space for ${label_on[$d]}: $((f / 1000)) GB free, it needs about $(( (n + 999) / 1000 )) GB more." "Free some space there, or choose another place in the launcher's Settings."
    info "disk ok for ${label_on[$d]}: $((f / 1000)) GB free"
  done
elif [ "$(stat -c %d "$WORK")" = "$(stat -c %d "$GAME")" ]; then
  used_mb=$(du -smc "$WORK" "$DISC" | tail -1 | cut -f1); need_mb=$(need_left "$NEED_MB" "$used_mb")
  free_mb=$(free_mb_of "$WORK")
  [ "$free_mb" -ge "$need_mb" ] || die "not enough free space: $((free_mb / 1000)) GB free, the build needs about $(( (need_mb + 999) / 1000 )) GB more." "Free some space, then try again. Finished parts are kept."
  info "disk ok: $((free_mb / 1000)) GB free (needs about $(( (need_mb + 999) / 1000 )) GB)"
else
  # Build files 7 GB + tools 1.3 GB on the build drive; disc files 2.4 GB + the game 0.5 GB on the game drive.
  wused=$(du -smc "$WORK" | tail -1 | cut -f1); gused=$(du -smc "$DISC" | tail -1 | cut -f1)
  wneed=$(need_left 8300 "$wused"); gneed=$(need_left 2900 "$gused")
  wfree=$(free_mb_of "$WORK"); gfree=$(free_mb_of "$GAME")
  [ "$wfree" -ge "$wneed" ] || die "not enough free space for the build files ($WORK): $((wfree / 1000)) GB free, they need about $(( (wneed + 999) / 1000 )) GB more." "Free some space there, or choose another place in the launcher's Settings > Build files."
  [ "$gfree" -ge "$gneed" ] || die "not enough free space for the game ($GAME): $((gfree / 1000)) GB free, it needs about $(( (gneed + 999) / 1000 )) GB more." "Free some space on internal storage, then try again. Finished parts are kept."
  info "disk ok: build files on $WORK ($((wfree / 1000)) GB free), game on internal storage ($((gfree / 1000)) GB free)"
fi
mem_mb=$(awk '/MemAvailable/ {print int($2 / 1024)}' /proc/meminfo); cpus=$(nproc)
[ "$mem_mb" -ge 3000 ] || die "only $mem_mb MB of memory free; compiling needs at least 3 GB." "Close other programs (browsers, games) and try again."
# The biggest files (the VU1 programs) take about 3 GB each to compile, so that is what every job is counted as.
jobs=$(( mem_mb / 3000 )); [ "$jobs" -gt "$cpus" ] && jobs=$cpus; [ "$jobs" -gt 4 ] && jobs=4
JOBS="${JOBS:-$jobs}"; info "memory ok: $mem_mb MB free, $JOBS compile jobs at once"

# ---------------------------------------------------------------- 2. find the game
step "Finding your game disc"
src="${1:-}"
if [ -z "$src" ]; then
    if [ -f "$DISCDATA/SLUS_209.98" ] && [ -f "$DISCDATA/.complete" ]; then src="$DISCDATA"
    elif [ "$DISCDATA" != "$DISC" ]; then die "the disc files aren't in $DISCDATA." "If they are on an SD card, put it back in. Or give your Budokai 3 ISO again, so they are extracted afresh."
    else die "no game disc given." "Give the path to your Budokai 3 ISO (USA Greatest Hits, made from your own disc)."; fi
fi
[ -e "$src" ] || die "not found: $src" "If it is on an SD card or a USB drive, check that it is connected."
src="$(cd "$(dirname "$src")" && pwd)/$(basename "$src")"
unsupported() { die "this is not a supported Budokai 3 version (SLUS_209.98 checksum $1)." "Supported: the USA Greatest Hits release, SLUS-20998." \
                    "PAL and Japanese versions, the first USA print and mods do not work with this build."; }
check_elf() {  # check_elf FILE -> prints the edition, or dies
    local sha; sha=$(sha256sum "$1" | cut -d' ' -f1)
    case "$sha" in
        "$ELF_SHA256_GH") echo "Greatest Hits (USA)" ;;
        "$ELF_SHA256_DELUXE") [ "${B3_ALLOW_DELUXE:-0}" = 1 ] || unsupported "$sha"; echo "Deluxe Edition Beta 1 mod" ;;
        *) unsupported "$sha" ;;
    esac; }
info "using $src"

# ---------------------------------------------------------------- 3. extract or copy the disc files
step "Preparing the disc files"
# Extraction and moves go to a .partial folder on the target drive first and only replace anything once complete, so an
# interruption never loses working disc files. The saves in game/disc/mc0 and mc1 are never moved by this step.
keep_saves_only() { # keep_saves_only DIR: removes the disc files from game/disc, keeping mc0, mc1 and SLUS_209.98
    local d=$1 e; [ "$d" = "$DISC" ] || return 1
    for e in "$d"/* "$d"/.complete; do
        [ -e "$e" ] || continue
        case "$(basename "$e")" in mc0|mc1|SLUS_209.98) ;; *) rm -rf "${e:?}" ;; esac
    done; }
same_disc_files() { diff -rq -x mc0 -x mc1 -x .complete "$1" "$2" >/dev/null 2>&1; }
put_disc_files() { # put_disc_files FROM_FOLDER: copies the disc files (not the saves) to $WANT and checks the copy
    local from=$1 tmp
    if [ "$WANT" = "$DISC" ]; then
        # Into game/disc: copy beside the saves, never over them.
        tmp="$GAME/disc.partial"; rm -rf "${tmp:?}"; mkdir -p "$tmp"
        (cd "$from" && find . -mindepth 1 -maxdepth 1 ! -name mc0 ! -name mc1 ! -name .complete -exec cp -r {} "$tmp"/ \;)
        same_disc_files "$from" "$tmp" || { rm -rf "${tmp:?}"; die "the copy of the disc files does not match the original." "Check the drives; nothing was changed."; }
        mkdir -p "$DISC"; keep_saves_only "$DISC"
        (cd "$tmp" && find . -mindepth 1 -maxdepth 1 -exec mv -f {} "$DISC"/ \;); rmdir "$tmp"
    else
        tmp="$WANT.partial"; rm -rf "${tmp:?}"; mkdir -p "$tmp"
        (cd "$from" && find . -mindepth 1 -maxdepth 1 ! -name mc0 ! -name mc1 ! -name .complete -exec cp -r {} "$tmp"/ \;)
        same_disc_files "$from" "$tmp" || { rm -rf "${tmp:?}"; die "the copy of the disc files on $(dirname "$WANT") does not match the original." "Check the card or drive; nothing was changed."; }
        rm -rf "${WANT:?}"; mv "$tmp" "$WANT"
    fi
    touch "$WANT/.complete"; }
have_disc=0; [ -f "$DISCDATA/SLUS_209.98" ] && [ -f "$DISCDATA/.complete" ] && have_disc=1
if [ "$src" = "$DISCDATA" ] || { [ $have_disc = 1 ] && [ "$src" != "$DISCDATA" ]; }; then
    [ $have_disc = 1 ] && [ "$src" != "$DISCDATA" ] && info "the disc files are already there: keeping them"
    if [ "$WANT" != "$DISCDATA" ]; then
        info "moving the disc files (about 2.4 GB) from $DISCDATA to $WANT; your saves stay in $DISC"
        put_disc_files "$DISCDATA"
        old="$DISCDATA"; DISCDATA="$WANT"
        if [ "$WANT" = "$DISC" ]; then rm -f "$LOCFILE"; else echo "$WANT" > "$LOCFILE"; fi
        # The old copy goes only after the new one is checked and recorded. Only our own folder names are ever removed.
        if [ "$old" = "$DISC" ]; then keep_saves_only "$DISC"
        elif [ "$(basename "$old")" = budokai3-recomp-disc ]; then rm -rf "${old:?}"; fi
        info "moved"
    fi
else
    tmp="$WANT.extract"; [ "$WANT" = "$DISC" ] && tmp="$GAME/disc.partial"
    rm -rf "${tmp:?}"
    if [ -d "$src" ]; then
        [ -f "$src/SLUS_209.98" ] || die "$src has no SLUS_209.98." "Give the folder that holds SLUS_209.98, SYSTEM.CNF, MODULES and USR."
        check_elf "$src/SLUS_209.98" >/dev/null
        info "copying $src (about 2.4 GB)"; mkdir -p "$tmp"; cp -r "$src"/. "$tmp"/; rm -rf "${tmp:?}/mc0" "${tmp:?}/mc1"
    else
        case "${src,,}" in *.iso) ;; *) die "$src is not an .iso file or a folder." ;; esac
        iso_mb=$(( $(stat -c %s "$src") / 1048576 ))
        [ "$iso_mb" -gt 1500 ] || die "$src is only $iso_mb MB; a Budokai 3 ISO is about 2.3-4.3 GB. Is the copy complete?"
        info "extracting $(basename "$src") ($iso_mb MB); your ISO is only read"
        python3 -I "$PKG/scripts/iso_extract.py" "$src" "$tmp" || die "could not read the ISO." "Is it a PS2 DVD image (.iso)? BIN/CUE, CHD and CSO are not supported: convert to ISO first."
        [ -f "$tmp/SLUS_209.98" ] || { rm -rf "${tmp:?}"; die "the ISO has no SLUS_209.98: it is not Budokai 3 (USA)."; }
        check_elf "$tmp/SLUS_209.98" >/dev/null
    fi
    if [ "$WANT" = "$DISC" ]; then
        # Saves from an earlier, unfinished or damaged disc folder move across; nothing is thrown away.
        for m in mc0 mc1; do [ -d "$DISC/$m" ] && mv "$DISC/$m" "$tmp/$m"; done
        if [ -e "$DISC" ]; then rm -rf "${GAME:?}/disc"; fi
        mv "$tmp" "$DISC"; rm -f "$LOCFILE"
    else
        rm -rf "${WANT:?}"; mv "$tmp" "$WANT"; echo "$WANT" > "$LOCFILE"
        mkdir -p "$DISC"; keep_saves_only "$DISC"
    fi
    DISCDATA="$WANT"; touch "$DISCDATA/.complete"
fi
# game/disc always has its own copy of SLUS_209.98 (3 MB): the build reads it, and run.sh starts the game with it.
if [ "$DISCDATA" != "$DISC" ]; then
    cmp -s "$DISCDATA/SLUS_209.98" "$DISC/SLUS_209.98" || cp "$DISCDATA/SLUS_209.98" "$DISC/SLUS_209.98"
fi
edition=$(check_elf "$DISC/SLUS_209.98")
for p in SYSTEM.CNF MODULES USR; do [ -e "$DISCDATA/$p" ] || die "the disc files are incomplete ($DISCDATA/$p is missing)." "Try again and choose your ISO, so they are extracted afresh."; done
mkdir -p "$DISC/mc0" "$DISC/mc1"; touch "$DISCDATA/.complete"
info "game: $edition, disc files in $DISCDATA, saves in $DISC"

# ---------------------------------------------------------------- 4. saves and updates
step "Checking for an earlier install"
version=$(cat "$PKG/VERSION" 2>/dev/null || echo dev)
patch_sum=$(sha256sum "$PKG/patches/all-runtime-changes.diff" | cut -c1-16)
if [ -f "$STATE" ]; then
    info "installed before: version $(sed -n 's/^version=//p' "$STATE") (this one: $version)"
    if [ "$ENGINE" != 1 ] && [ -n "$(ls -A "$DISC/mc0" "$DISC/mc1" 2>/dev/null)" ]; then   # the launcher makes its own backup first
        b="$DATA/save-backups/$(date +%Y-%m-%d_%H%M%S)-before-install"; mkdir -p "$b"; cp -a "$DISC/mc0" "$DISC/mc1" "$b"/
        diff -r "$DISC/mc0" "$b/mc0" >/dev/null && diff -r "$DISC/mc1" "$b/mc1" >/dev/null || die "the save backup in $b does not match." "Check the drive; nothing else was changed."
        info "saves backed up to $b"
    fi
else info "first install"; fi
# A newer patch cannot go on top of an older one: take the old one off first, using the copy kept in work/, and put the new one on.
# That rewrites every patched file, so files that end up with the same contents get their old dates back: the build then compiles
# only what really changed (Beta 1 compiled nearly everything again). The dates come from the tree as it was just before this
# update, and only files that are byte for byte the same get them, so a changed file is always compiled.
swap_patch() { # swap_patch TREE NEW_PATCH KEPT_COPY
    local tree=$1 new=$2 kept=$3
    [ -d "$tree/.git" ] || return 0
    if git -C "$tree" apply --reverse --check "$new" 2>/dev/null; then return 0; fi    # already this version
    if git -C "$tree" apply --check "$new" 2>/dev/null; then return 0; fi              # nothing applied yet
    local before="$WORK/before-update" f same=0 all=0
    rm -rf "${before:?}"                                     # never use a copy left by an update that was interrupted
    if [ -f "$kept" ] && git -C "$tree" apply --reverse --check "$kept" 2>/dev/null; then
        while IFS= read -r -d '' f; do
            [ -f "$tree/$f" ] || continue
            mkdir -p "$before/$(dirname "$f")"; cp -p "$tree/$f" "$before/$f"
        done < <(git -C "$tree" apply --numstat -z "$kept" | cut -z -f3-)
        if git -C "$tree" apply --reverse "$kept" 2>/dev/null && git -C "$tree" apply "$new" 2>/dev/null; then
            while IFS= read -r -d '' f; do
                all=$((all + 1))
                if cmp -s "$before/$f" "$tree/$f"; then touch -r "$before/$f" "$tree/$f"; same=$((same + 1)); fi
            done < <(cd "$before" && find . -type f -print0)
            rm -rf "${before:?}"
            info "patches updated in ${tree##*/}: $same of $all patched files are unchanged"; return 0
        fi
        rm -rf "${before:?}"
    fi
    info "${tree##*/} cannot be updated in place: it is downloaded again (your game and saves are not touched)"
    rm -rf "${tree:?}"
}
swap_patch "$WORK/PS2Recomp" "$PKG/patches/all-runtime-changes.diff" "$WORK/applied-runtime-changes.diff"
swap_patch "$WORK/pcsx2-gs" "$PKG/patches/pcsx2-gs-changes.diff" "$WORK/applied-pcsx2-gs-changes.diff"
cp "$PKG/patches/all-runtime-changes.diff" "$WORK/applied-runtime-changes.diff"
cp "$PKG/patches/pcsx2-gs-changes.diff" "$WORK/applied-pcsx2-gs-changes.diff"

# ---------------------------------------------------------------- 5. build
step "Building the game from your disc (60-90 min on a Steam Deck)"
export B3_PORTABLE=1 B3_ELF="$DISC/SLUS_209.98" B3_TEST="$GAME" B3_WORK="$WORK" B3_TOOLCHAIN="$WORK/toolchain" JOBS
/bin/bash "$PKG/setup.sh" all 9>&- || die "the build stopped (see the last lines above)." \
    "Most common: no internet connection, a full drive, or too little free memory (close other programs)." \
    "Try again: finished parts are kept and skipped."
[ -x "$GAME/ps2EntryRunner" ] && [ -x "$GAME/run.sh" ] || die "the build finished but the game program is missing."
nolib=$(ldd "$GAME/ps2EntryRunner" | awk '/not found/ {print $1}' | sort -u | tr '\n' ' ')
[ -z "$nolib" ] || die "the game is built, but this system lacks libraries it needs: $nolib" "SteamOS has them all; on another Linux, install the packages that contain them and try again."
printf 'version=%s\npatch=%s\nedition=%s\ndate=%s\n' "$version" "$patch_sum" "$edition" "$(date '+%Y-%m-%d %H:%M')" > "$STATE"

# ---------------------------------------------------------------- 6. picture settings
step "Picture settings"
if [ ! -f "$GAME/settings.txt" ]; then
    { echo "# Budokai 3 (Recomp) settings. Change them in the launcher (hold Select while it starts > Settings), or edit this file."
      echo "# A Steam launch option wins over this file, e.g.  PS2X_WIDESCREEN=16:9 %command%"
      echo "widescreen = 4:3    # 4:3 (original), 16:10 (Steam Deck screen), 16:9 (most TVs/monitors), auto (follows the window)"
      echo "upscale = 1    # 1 (PS2 resolution), 2, 3 (sharper)"; } > "$GAME/settings.txt"
fi
info "$(grep -E '^(widescreen|upscale)' "$GAME/settings.txt" | cut -d'#' -f1 | tr -s ' \n' ' ')"

# ---------------------------------------------------------------- 7. shader warm-up (never fails the install)
step "Preparing the graphics (about a minute)"
if [ "${B3_NO_WARMUP:-0}" = 1 ]; then info "skipped"
elif [ -z "${DISPLAY:-}" ]; then info "skipped: no screen here (the first start may stutter a little)"
else
    PS2X_WARMUP=60 PS2X_DECK_PAD=0 B3_LOG="$WORK/warm-up-log.txt" timeout -k 5 120 /bin/bash "$GAME/run.sh" >/dev/null 2>&1 9>&- || true
    if grep -aq '^\[warm-up\] done' "$WORK/warm-up-log.txt" 2>/dev/null; then info "done: $(du -sh "$GAME/pcsx2-cache" 2>/dev/null | cut -f1) of prepared graphics"
    else info "NOTE: the preparation run did not finish (details: $WORK/warm-up-log.txt). The game is installed; the first start may stutter a little."; fi
fi

info "writing everything to the drive"; sync
echo; echo "== Done in $(( ($(date +%s) - T0) / 60 )) min. The game is in $GAME, your saves in $DISC/mc0$( [ "$DISCDATA" != "$DISC" ] && echo ", the disc files in $DISCDATA")."
if [ "$ENGINE" = 1 ]; then echo "@@B3 DONE"; fi
exit 0
