# Beta 3 prep: texture packs (chat, 29 Dec)

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

`0001-texture-packs.diff`, for this repo's `gs_pcsx2`. Apply after `beta2/quickmenu/0003-gs-bridge-live-graphics.diff`
(checked: both apply to a clean checkout of beta2-prep at 062a10a, and the result builds).

## What it does
- Builds PCSX2's real texture replacement code (`GSTextureReplacements.cpp`, `GSTextureReplacementLoaders.cpp`, at our
  pinned d6579d87) in place of the stubs in `shim/stubs.cpp`.
- **Pack folder:** `PS2X_TEXTURES_DIR`, else `~/.local/share/budokai3-recomp/textures`. A pack goes in
  `<folder>/SLUS-20998/replacements/` as PNG or DDS files named by texture hash, exactly as PCSX2 lays them out, so a
  PCSX2 pack made for this version should work by copying its folder in. Replacements can be bigger than the original
  (HD).
- `PS2X_TEXTURE_PACKS` = on (default) | off. With no pack installed this costs nothing: PCSX2 only hashes textures when a
  pack has replacements. Packs load in the background (a texture may appear a moment late rather than stutter); a whole
  pack is never loaded up front.
- `PS2X_TEXTURE_DUMP` = off (default) | on: saves the game's textures to `<folder>/SLUS-20998/dumps/` for pack makers.
- **Zip packs aren't supported:** no libzip, because SteamOS may not have it and the build uses SteamOS's libraries.
  `shim/include/zip.h` + `shim/zip_unavailable.cpp` stand in for it, so every zip open fails safely. If
  `SLUS-20998.zip` is in the folder without an unzipped folder, the log says to unzip it.
- Log line at start: `[pcsx2gs] texture packs: on, dumping: off, folder .../SLUS-20998`.

## Tested in chat (software OpenGL, llvmpipe)
- `test/gs_texpacktest.cpp`, no game data: uploads a made-up 32x32 checker texture and draws it on a sprite.
  - `dump`: the texture is saved as `dumps/<hash>.png`.
  - A 128x128 magenta PNG with that name in `replacements/`, then `replace`: the sprite turns magenta (PASS).
  - Same with `PS2X_TEXTURE_PACKS=off`: the sprite stays the original green, as it should.
  - A bare `SLUS-20998.zip`: no crash, the message above.
- `gs_selftest` still passes. Built with clang as setup.sh does.

## Not tested
- The real game and a real pack: memory use and loading on the Deck, and whether our upscale fixes change which textures
  match (some packs may need their dumps redone with our settings).
- Whether packs made for other releases (e.g. the original US version, not Greatest Hits) match: hashes are of texture
  data, so maybe, but not checked.

## Settings (chat, 29 Dec, later)
- `0002-runtime-settings-keys.diff` (runtime, after `modloader/0001-mod-loader-runtime.diff`): `texture_packs = on|off`
  and `texture_dump = off|on` in settings.txt, handed on as PS2X_TEXTURE_PACKS / PS2X_TEXTURE_DUMP like every other
  key. Checked with the settings reader's tests plus four new checks (defaults, file values, a bad value, a launch option
  winning): 176 of 176.
- The launcher rows are in `modloader/0002-launcher-mods-screen.diff` (one "Mods and texture packs" screen for both).
  The launcher also tells the game where the folders are (PS2X_MODS_DIR, PS2X_TEXTURES_DIR; a launch option wins).

## Still to do
- Deck: build with the patches, start the game with `PS2X_TEXTURE_DUMP=on` for a minute of a fight (check the dumps
  appear and the frame rate), then a hand-made test replacement for one dumped texture.
- Packs come from their makers. The project never hosts, bundles or links to game-derived art.

## Deck results (2 Jan, the real game)

- Dumping one fight (menus included): 2,120 files, 291 MB, still about 60 vblanks/s.
- A dumped texture (the arena floor) with its colours inverted showed in the next run; `texture_packs = off` brought the original back.
- **The log counts matches but doesn't name them.** With a pack installed it says, every 60 seconds and once when it closes (not if it is killed):
  `[textures] replacements: N loaded, M textures looked up (the pack has P files)`. N stuck at 0 means nothing in the pack matches this
  game's textures. Each texture is counted once. Without a pack there is no such line. PCSX2's own line that names each
  match exists only in debug builds.
- Some textures (fighter portraits beside the health bars, stage icons) share their 128x128 or 256x256 area with other, changing
  data, so the same picture was dumped many times under different names. A pack can only match the versions it has.
