# Mod loader core (prep for after Beta 2)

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
