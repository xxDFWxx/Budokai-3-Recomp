# Mod loader core (prep for after Beta 2)

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

## Making a mod (short guide)

**What a mod is:** a folder in `~/.local/share/budokai3-recomp/mods/` that holds replacement files. The disc files are never changed.

```
mods/
  enabled.txt                 which mods are on, one folder name per line
  my-mod/
    mod.txt                   name = ..., author = ..., version = ...
    USR/DATA_CMN.AFS/#1234    replaces entry 1234 of that archive
```

1. **Use entry numbers.** This game's archives have no file names inside, so a replacement is called `#` and the entry's number, with no
   extension: `#1234`. Numbers start at 0. Names from other tools (`file_1234.bin` and so on) don't work.
2. **Later lines in enabled.txt win.** If two mods replace the same entry, the one further down is used. The launcher (Settings > Mods and
   texture packs) writes this file; X moves a mod earlier.
3. **A replacement must be in the format the game expects** at that place: same kind of file, uncompressed. It may be bigger than the original,
   but a much bigger one could crash the game.
4. **Check the log** (`budokai3-log.txt`): one `[mods]` line for each replaced entry, and a clear line for anything wrong.

### Finding an entry's number

- `python3 modloader/afs_entries.py USR/DATA_CMN.AFS` (run it from this repo's folder; USR is in the game's disc folder) lists every entry's number, size and first four letters. These say what it is:
  `#AMT` = textures, `#AMO` = a model, `#AMB` = a box with several parts, `#AMM` = animations.
- `--copy 1234 FILE` copies one entry out to look at. An AFS tool that shows numbers does the same job; check that it counts from 0.
- Entries that belong together are often next to each other, so once you know one, look at its neighbours.
- To be sure, make a test mod that swaps two entries of the same kind and size, and see what changes in the game.

Please share only your own work, never files copied out of the game.

### Worked example: swapping two pictures

The mod used for the Deck test swaps the two big Goku portraits behind the fighters on the character select screen, entries 3924 and 3925 of
`USR/DATA_CMN.AFS`. It contains no new art, so it is a good first try:

1. Copy both entries out: `--copy 3924 a` and `--copy 3925 b`.
2. Make `mods/portrait-swap/USR/DATA_CMN.AFS/`. Put `b` in it as `#3924` and `a` as `#3925`.
3. Write `mods/portrait-swap/mod.txt` with a `name =` line.
4. Turn it on in the launcher (or add the line `portrait-swap` to enabled.txt) and start the game.
5. The log shows a `[mods]` line for each of the two entries. On character select, the blue and the red picture have changed places.
6. A second mod holding only the original `#3924`, on a later line, puts that one picture back. On an earlier line it has no effect.

## Background

Written in chat on 2026-12-25. Not used by the game yet. Learned from the idea behind Burst Limit Recompiled's virtual
archive; no code copied (that repo has no licence). Tested only with made-up archives; no game data anywhere here.

## What it does
`AfsOverlay` presents a **virtual copy of one AFS archive** (Budokai 3 keeps its data in AFS archives such as
`USR/DATA_CMN.AFS`): the original bytes, with a patched table of contents and replacement files spliced in. The
player's disc files are never changed; turning mods off just means not using the overlay.

- A replacement that fits its entry's original slot (rounded up to 2048 bytes) is served in place.
- A bigger one is appended past the end of the archive, and the table of contents points there.
- The name table's size fields are patched too. Later replacements of the same entry win.
- `test_afs_overlay.cpp`: 27 checks (parse both name-table layouts, in place, appended, slot fully covered, original
  untouched, later wins, disc-sector mode, bad input). Clean under ASan/UBSan.

## For the Deck: integrating it (after Beta 2)
1. **Confirm the format:** check that Budokai 3's archives really are standard AFS (`AFS\0` header, entry table,
   48-byte name entries) by parsing `DATA_CMN.AFS` read-only. Report the entry count and a few names. Don't publish
   any listing of the game's files.
2. **Find where the runtime reads disc data:** `sceCdRead` and the file lookups (`sceCdSearchFile`, seen in the logs).
   - If reads map to a file and offset (the extracted `game/disc` folder): open one overlay per modded archive with
     the default `appended_base`, and route reads that fall in that file through `AfsOverlay::read()`.
   - If reads are by disc sector from one image: pass an `appended_base` past the end of the disc, so appended data
     can't collide with the next file, and map those sectors to the overlay.
   - Reads past a file's original end must be allowed for appended entries.
3. **Mods folder (proposal):** `~/.local/share/budokai3-recomp/mods/<mod name>/<ARCHIVE NAME>/<entry name>`, plus a
   `mod.txt` (name, author, version). The launcher's Settings get a Mods screen with on/off toggles and an order
   (later mods win). Nothing is bundled: mods come from their makers.
4. **Risks to test:** the game may have fixed-size buffers, so a much bigger replacement could crash it. That's the mod
   maker's problem, but the log should name the replaced entries so bug reports show it. Also check loading speed
   with many replacements.

## Runtime side (chat, 29 Dec): `0001-mod-loader-runtime.diff`

Applies after the Beta 2 chain: `patches/all-runtime-changes.diff`, `beta2/rumble/0001`, `beta2/quickmenu/0001`,
`beta2/quickmenu/0002`, then this (checked: all five apply to a clean PS2Recomp a25c97a and match what was tested).

- **Where it hooks in:** `registerCdFile` (the first `sceCdSearchFile` for a disc file) asks `mod_loader::prepareFile`;
  if any enabled mod replaces entries in that archive, an `AfsOverlay` is built and the game is told the (possibly
  bigger) size. The file's pseudo sectors are reserved for that size, so appended data can't run into the next file.
  `readHostRange` (every `sceCdRead` of an extracted disc file) serves that file from the overlay.
- **Mods folder:** `PS2X_MODS_DIR`, else `~/.local/share/budokai3-recomp/mods` (or `$XDG_DATA_HOME/...`).
  `enabled.txt` lists the mods that are on, one folder name per line, later lines win. No file = no mods, and nothing
  is logged. Inside a mod: `<archive path on the disc>/<entry name>` (any case), or `#<index>` for archives without
  names. Top-level files in a mod (mod.txt, a readme) are ignored. `PS2X_MODS=off` turns it all off.
- **Log:** one line per replaced entry, a line when an archive grows, and a clear line for every problem (missing mod
  folder, unreadable file, entry not found, not an AFS archive). Replacements over 256 MB are refused.
- **Not covered yet, but reported:** if the game opens a modded archive by name through EE or IOP file I/O instead of
  `sceCdRead`, the log says `[mods] WARNING: ... opened through ... doesn't cover yet`. Reads from a whole disc image
  (rather than the extracted folder) aren't covered either; Beta 1 and later use the extracted folder.
- **Tested in chat:** an end-to-end runtime test with a made-up archive (no game data): `sceCdSearchFile` reports the
  grown size, `sceCdRead` returns the patched table of contents, the original entry and the appended replacement in
  full, and the file on disk is unchanged. PS2Recomp's tests: 548 of 550 (the same 2 MPEG failures as without it).
- **Not tested:** the real game. Unknown until the Deck looks: whether Budokai 3 reads its archives with
  `sceCdRead` (the logs' `sceCdSearchFile` lines suggest so), and whether the archives are standard AFS.

## Launcher (chat, 29 Dec): `0002-launcher-mods-screen.diff`

A patch on beta2-prep's launcher (kept out of the branch itself so Beta 2's launcher doesn't change). Refreshed 31 Dec for
beta2-prep at 1cc0ad3: applies, builds, launcher tests 227 of 227 (was 209 of 209 on the older launcher) (new: mods list order from enabled.txt, missing mods dropped,
mod.txt name/author/version, file counts, saving and reloading the order, texture settings in settings.txt).

- Settings gains "Mods and texture packs" (item 5; the items below it shift by one, including the debug uninstall
  shortcut). Screenshot: `launcher-mods-screen.png` (made-up example mods, no game data).
- Each mod: its mod.txt name, author, version and file count; A or left/right turns it on or off; X moves an
  enabled mod earlier ("later wins"). A mod with no files below an archive folder says so (usually unpacked wrong).
- Texture packs on/off, "Save textures for pack makers", "Open the mods folder", "Open the texture folder" (Desktop
  Mode; in Game Mode a message gives the path).
- The list refreshes every few seconds, so a mod copied in shows up without reopening.
- The launcher passes PS2X_MODS_DIR and PS2X_TEXTURES_DIR to the game (a launch option wins).

### Still to do for the mod loader
- The Deck's read-only checks from step 1 above, with the patch applied: a test mod that swaps two entries of one
  archive with each other (so no new data is needed) and a look at the log and the game.

## 0003: a mod's `modes` folder is reserved (31 Dec)

A folder called `modes` (any case) inside a mod is skipped by the game and not counted by the launcher. It's kept
for a later version's game modes (ladders and challenges described in text files, run by the planned fight launcher),
so mods made for that version load cleanly on Beta 3. Before this, such a folder was already harmless (filed under an
archive name the game never opens), but it inflated the log's "archives affected" count and the launcher's file
count. Runtime test: the end-to-end mod test now has a `modes` folder and checks only 1 archive is affected (it
reports 2 with the skip removed). Launcher: the mods list test has `modes/` and `Modes/` folders; file counts unchanged.

## Deck results (2 Jan, the real game)

- All six archives on the disc (DATA_CMN, DATA_USA, LANG_USA, LANG_JPN, ADX_USA, ADX_JPN) are standard AFS, and none has a name
  table: **mods for this game must use `#<index>`**. The other big files are movies (`.SFD`, not AFS).
- A mod swapping two entries of DATA_CMN.AFS showed both on the character select screen; `[mods]` named both. A second
  mod on a **later** line of enabled.txt won for its entry; on an earlier line it lost. `PS2X_MODS=off` worked.
- Loading the character select screen took the same time with and without the mod (2.2-2.5 s, 7 runs).
- The launcher listed both mods with the right file counts; a `modes` folder wasn't counted.
