# Beta 3 prep: texture packs (chat, 29 Dec)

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

## Still to do
- Settings: `texture_packs` / `texture_dump` keys in settings.txt (runtime's player_settings table, which hands them on
  as these PS2X_ variables) and launcher rows (Texture packs on/off, "Save textures for pack makers", "Open the
  texture folder").
- Deck: build with the patches, start the game with `PS2X_TEXTURE_DUMP=on` for a minute of a fight (check the dumps
  appear and the frame rate), then a hand-made test replacement for one dumped texture.
- Packs come from their makers. The project never hosts, bundles or links to game-derived art.
