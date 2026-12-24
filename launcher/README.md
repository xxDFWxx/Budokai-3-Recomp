# Budokai 3 (Recomp) launcher (Beta 1, work in progress)

One program that is both the installer and the start screen. Written in chat on 2026-12-24 to the design spec
(`launcher-design.md` in the project); the Deck connects it to the Zig build, tunes it in Game Mode and packages it.

## What works now (tested in the cloud workspace, not on a Deck yet)

- **Core (`src/core/`)**, covered by `b3launcher_tests` (78 checks, clean under ASan/UBSan):
  - ISO 9660 reader; finds `SLUS_209.98`, checks its SHA-256 against the Greatest Hits value (the same value as install.sh), and reads `SYSTEM.CNF` so a European/Japanese disc gets a clear message. It only reads the ISO.
  - Disc finder: `*.iso` over 1.5 GB in Downloads, Games, Desktop, Documents, Emulation, home, `/run/media/*` (SD cards), and the program folder and its parent. Names containing "budokai" come first, then the newest.
  - System checks: x86-64-v3 flags, free space, memory (the same limits as install.sh).
  - `settings.txt` read/write (keeps comments and other lines), and `launcher.ini`.
  - Install runner: starts `install.sh` with `B3_ENGINE=1 B3_YES=1 B3_GAME_DIR=…`, reads its output without blocking, and works out the progress, the status line and a time estimate (from the compile rate, so resumed builds estimate correctly). Logs go to `logs/install-<stamp>.txt`. Stopping it kills the whole process group.
  - Update check (notify only): the GitHub releases API through `curl`, skipping drafts and releases without a launcher archive (so the alpha releases are ignored); "Not now" snoozes that version for a day. Download only after "Update now", checked against the `.sha256` asset, then unpacked safely (one top folder, no `..`, no absolute paths) and copied file by file (each old file is removed first, so the running launcher isn't overwritten in place).
  - Saves: backups of `game/disc/mc0` and `mc1` into `save-backups/<stamp>-<reason>/`, checked byte for byte. Restore backs up the current cards first. Every delete is checked with `is_inside()`.
  - Alpha saves: finds alpha installs (`<folder>/game/.installed` with files in `game/disc/mc0` or `mc1`, up to 3 folders deep in home, Downloads, Desktop, Games, Documents and SD cards) and copies their cards in after checking them. It's offered after the first install when the new cards are empty, and in Saves → "Import saves from an older install". The old folder is only read; a "from-alpha" copy goes into the backups too.
  - Sleep: the build runs under `systemd-inhibit --what=sleep:idle` when a quick test inhibit works (`B3_NO_INHIBIT=1` turns it off).
  - Steam: `steamos-add-to-steam` on a `.desktop` entry named **Budokai 3 (Recomp)**. Starting the game replaces the launcher process with `game/run.sh` (`execl`), so Steam keeps tracking it.
- **Screens (`src/ui/`)**: raylib only (no ImGui), on a fixed 1280x800 canvas scaled to the window. Controller first: D-pad/stick, A, B, X, Select; keyboard and mouse too. All the screens render under Xvfb (the screenshots are in chat): welcome, find disc, browse, checking, wrong disc, system problems, picture shape, resolution, confirm, installing, failed, add to Steam, done, start, settings, update offer, downloading, saves, restore, help, uninstall dialogs, splash.
- **Binary**: needs only libc and libm (GLFW loads X11 and GL at run time; libstdc++ is static). Built here against glibc 2.38; the shipped build should target glibc 2.34 with Zig, like the runtime.

## Flow (as decided)

- **First run:** Welcome → find the disc → check it → system check → picture shape → resolution → confirm → build → Add to Steam (skipped when started from Steam) → Done. The picture questions come **before** the build, so the player can walk away for the hour (a small change from the spec).
- **Later starts:** a 1.2 s splash ("Hold Select (or B) for options"), while the update check runs (up to 3 s). If a new version is offered and not snoozed → the update screen. Otherwise → straight into the game.
- **Start screen** (held Select/B, "Always show this screen", or after setup): Play, Settings, Updates, Saves, Help and logs, Quit.
- **An interrupted install** (`install_in_progress=1` in launcher.ini) → "Finish setting up?" → Resume (install.sh skips finished stages).
- **Program files newer than the built game** (VERSION ≠ `.installed` version) → the start screen offers "Finish updating" (rebuild).

## Engine protocol (install.sh, `B3_ENGINE=1`)

install.sh now also prints these lines (added on this branch; the normal output is unchanged):

```
@@B3 STEP <n> <total> <text>
@@B3 ERROR <text>
@@B3 HINT <text>
@@B3 DONE
```

With `B3_ENGINE=1`, step 7 doesn't write the menu entry (the launcher does). Tested against the real install.sh with a fake ISO: STEP 1–3, then ERROR and HINT, exit 1. The launcher also understands the plain output (`[n/7]` steps, setup.sh's `=== 4/6 … ===` stages, ninja's `[done/total]`, and `ERROR:` / `  -> ` lines), so the Deck's newer install.sh only needs to keep those shapes.

## For the Deck: what's left

1. **Zig, no container:** install.sh still requires Ubuntu 24.04 and apt. Switch it (or a new `install-engine.sh` the launcher calls) to the bundled Zig toolchain on plain SteamOS, as proven on 2026-12-24. Keep the `@@B3` lines. Raise `kNeedBytes` in `src/ui/app.cpp` if the Zig build needs more than 10 GB (work/zigtest was 7.1 GB).
2. **Where things live:** the build's `work/` folder is still in the program folder (install.sh's `$PKG/work`). Consider moving it to the data folder, so updates and deletes of the program folder can't touch it. Uninstall already removes `program/work` (only if install.sh and VERSION are next to it).
3. **Build the launcher with Zig** for glibc 2.34 (`-DB3L_RAYLIB_DIR` to a local raylib 5.5 checkout, or let CMake fetch it) and put `budokai3-launcher` in the release archive's top folder, next to install.sh and VERSION (apply_update checks for all three).
4. **Release archive layout:** `budokai3-recomp-<tag>.tar.xz` with one top folder, plus `budokai3-recomp-<tag>.tar.xz.sha256`. xxDFWxx uploads both by hand (decided).
5. **Game Mode checks** (things only real hardware shows):
   - the window fills the screen; text is readable at Deck size;
   - the Steam virtual pad works: A, B, X, the D-pad and the stick (raylib's mapping for the Xbox-style pad), and holding Select (`GAMEPAD_BUTTON_MIDDLE_LEFT`) on the splash. Remember today's phantom Start press: check for stray presses here too;
   - the hand-over to the game: the launcher closes its window and execs run.sh; gamescope should switch focus to the game window;
   - `steamos-add-to-steam` with the `.desktop` file: check the shortcut gets the name "Budokai 3 (Recomp)" (if Steam names it after the file, switch to a `budokai3-recomp` wrapper script named after the game);
   - fonts: `fc-match` picks the system sans font; the fallback list has SteamOS's Noto and DejaVu paths;
   - sleep during the install: check that systemd-inhibit blocks it in Game Mode (Steam may suspend on its own);
   - the alpha save import with a real alpha-1 folder.
6. **Shader warm-up** (design step 5) isn't in the launcher yet: add it as a last install step (a hidden, muted 60 s run), or as `@@B3 STEP` lines from install.sh.
7. **docs/INSTALL-STEAMDECK.md** is rewritten for Beta 1 on this branch. Check its facts on the Deck: the archive name, "about 15 GB", "60–90 minutes", and that double-clicking `budokai3-launcher` in Dolphin starts it (the executable bit must survive the archive).
8. **README.md and docs/RELEASING.md** are rewritten for Beta 1 on this branch (players' front page; the hand-upload steps for xxDFWxx). Check every fact in README.md against what Beta 1 actually ships before the merge.
9. **Not done:** cleaning up old downloads after a failed apply; a rollback if `apply_update` fails halfway (it reports which file failed; running the update again fixes it).

## Build and test

```
cmake -S launcher -B build-launcher -G Ninja -DCMAKE_BUILD_TYPE=Release   # add -DB3L_RAYLIB_DIR=/path/to/raylib-5.5 to skip the download
ninja -C build-launcher
./build-launcher/b3launcher_tests
B3_DATA_DIR=/tmp/b3data B3_PROGRAM_DIR=$PWD ./build-launcher/budokai3-launcher     # a test data folder, not your real one
```

Screenshots of one screen with made-up data (for development; players never see this):
`B3L_SCREEN=settings B3L_SHOT=/tmp/settings.png ./build-launcher/budokai3-launcher` (the names are in `App::debug_screen`).

Environment overrides: `B3_DATA_DIR`, `B3_PROGRAM_DIR`, `B3_GAME_DIR`, `B3_FONT`, `B3_NO_INHIBIT=1`, `B3_ALLOW_DELUXE=1` (maintainer only).

**Update rehearsal without GitHub** (done in chat 2026-12-24, passed): `B3_RELEASES_URL=file:///path/releases.json` makes the
launcher read a local copy of the releases JSON, and its asset URLs may be `file://` too. Chat's rehearsal: offer found →
download → checksum OK → applied (VERSION replaced, a file not in the archive kept); with one byte appended to the archive the
checksum check refused it and the partial download was removed. Use this for checkpoint 3 instead of a public test release.
