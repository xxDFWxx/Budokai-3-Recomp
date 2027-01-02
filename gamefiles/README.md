# Beta 3: game files on the SD card (A4)

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

Lets players keep the game's disc files (about 2.4 GB) on an SD card or another Linux-formatted drive. The saves
(`game/disc/mc0`, `mc1`), the settings and the built game always stay on internal storage.

The Beta 2 run (30-31 Dec) measured the SD card as good as internal storage for playing.

## How it works

- **Launcher:** Settings > Game files, and "Choose where the game files go" on Ready to build. The drive list judges
  drives by the game files' own needs (2.4 GB, Linux filesystem, writable), not the build files' 8 GB. Choosing a
  place offers "Move now" (runs the setup again; saves backed up first; only what changed is rebuilt) or "Move at
  the next update". Uninstall also removes the card's `budokai3-recomp-disc` folder (that name only).
- **install-engine.sh:** `B3_DISC_DIR` says where the disc files should be ("" = `game/disc`; unset = leave them).
  `game/disc-location.txt` records where they are. Moves copy to a `.partial` folder, check it with `diff -r`,
  record the new place, and only then remove the old copy. The saves are never moved. The card's folder must be a
  mounted drive: an empty folder left where a card was mounted is refused, so nothing is ever written there.
  `game/disc` keeps its own copy of `SLUS_209.98` (3 MB), which the build and `run.sh` use.
- **run.sh:** reads `disc-location.txt` and passes `PS2X_DISC_DIR`. If the card is out, it stops with a message
  (saves are safe) instead of starting the game without its files.
- **Runtime** (`0001-runtime-disc-folder.diff`, after the other Beta 3 runtime patches): `PS2X_DISC_DIR` moves the
  disc root (`cdRoot`) only. The memory card folder stays next to the program's `SLUS_209.98`. A missing folder
  keeps the normal place.

## Tested here (31 Dec)

- Runtime tests 549 of 551 (the 2 known movie-decoder failures, as before); new test passes. Three more full runs clean.
- install-engine.sh with a fake disc and a stub build, a real second drive as the card: fresh install internal; move
  to the card; run again unchanged; move back; fresh install straight to the card; card unplugged (refused, nothing
  made); empty leftover mount folder (refused); card files missing (clear message); card copy lost then re-copied
  from the disc folder. The save stayed byte for byte the same throughout, and each copy matched its source.
- run.sh: finds the files on the card; stops with a message when they're gone.
- Launcher tests 237 of 237 with ASan/UBSan (25 new). Screenshots of Settings, Game files and Ready to build.

## Still to check on the Deck

- A real move to the SD card and back with the real game: time taken, the save loads, movies and fights the same.
- How long "Move now" takes when nothing else changed.
- Game Mode start from the Steam shortcut with the files on the card, and with the card out.

## Deck results (2 Jan)

A real move to the SD card's root took 8.5 minutes in all and back 7.4 (from one place on the card to another, which is
the slowest case); all 27 files matched each time, the save and settings were untouched, and the opening and an HTC fight
ran as fast as before. With the card's folder missing, run.sh stopped with its message. Not tested: two different drives.
