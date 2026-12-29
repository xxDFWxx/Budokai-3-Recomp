# Beta 2 prep: graphics, colour and volume settings

Chat-side prep for Beta 2 items 3 and 4 (see the project's beta2-plan.md). **Wired into the game on 29 Dec** (`gs_pcsx2/bridge/gs_options*`, and `player_settings*` inside `patches/all-runtime-changes.diff`); the copies here are the same files, kept for the test.

## Measured on the Deck (29 Dec 2026)

Off-screen, mains power, 16:10, 2x, one COM vs COM fight per stage and option. Average (lowest 5 seconds), 60 = full speed:

| Option | World Tournament | Archipelago | Graphics chip busy |
|---|---|---|---|
| all off | 60.00 (60.0) | 59.97 (59.2) | 20% / 19% |
| fxaa | 59.95 (59.0) | 59.91 (58.8) | 25% / 21% |
| sharpen 50 | 59.97 (59.6) | 59.86 (59.4) | 24% / 22% |
| anisotropic 16 | 59.85 (58.4) | 59.86 (58.0) | 22% / 19% |
| colour 55/55/65/45 | 59.97 (59.4) | 59.86 (58.2) | 22% / 22% |
| all of them | 59.97 (59.4) | 59.92 (59.2) | 23% / 26% |

No clear cost: runs with everything off vary just as much (Archipelago averages 59.84-59.97, lowest 58.2-59.2), and the low window is nearly always the start of the fight, as in Beta 1 (57.6). One run each, so a cost under about 0.2 would not show.

- Everything off: an Archipelago picture identical to Beta 1's, every pixel.
- FXAA, sharpening and colour visibly change the picture. Anisotropic 16x showed no clear benefit, so the maintainer dropped it (29 Dec): it is out of the settings, the launcher and the renderer glue. An old `anisotropic` line in settings.txt is ignored.
- settings.txt: widescreen, upscale, volume, fxaa, sharpen, sharpen_strength and saturation were read and used.
- Dragon Universe overworld (one run each, average from 130 s in): Beta 2 59.87, Beta 1 59.85, Beta 2 with FXAA, sharpening and saturation 60 59.89. All three dip only on entering (54.8 / 54.8 / 55.2).
- Beta 2 test build: VU1 suite as Beta 1 (0 mismatches in the game and recorded data; the same 10 known differences in 460,000 random native runs; the deliberate error is caught). Unit tests 544 of 546 (the same 2 movie-decoder failures as Beta 1).
- Not done: Game Mode, battery, the maintainer's eyes, a full player install built from this source.

## What's here

| File | What it is |
|---|---|
| `player_settings.h/.cpp`, `player_settings_resolve.inl` | settings.txt reader, table-driven. Replaces the two-key table in `ps2ApplySettingsFile()` (patches/all-runtime-changes.diff). Same names, choices, defaults, environment variables and precedence for `widescreen` and `upscale`. |
| `gs_options.h/.cpp`, `gs_options_read.inl` | Turns the environment variables into plain values, plus a log line. No PCSX2 needed. |
| `gs_options_pcsx2.h/.cpp` | The two PCSX2-facing calls: `applyFromEnv(config)` and `sharpenForDownload(tex)`. |
| `test_graphics_settings.cpp` | 97 checks: the old keys unchanged, defaults, ranges, choices, messages, launch-option precedence, the values handed to PCSX2. |

## New settings.txt keys

| Key | Values | Default | Environment variable | PCSX2 field (pinned d6579d87) |
|---|---|---|---|---|
| `fxaa` | off, on | off | PS2X_FXAA | `FXAA` |
| `sharpen` | off, on | off | PS2X_SHARPEN | `CASMode` (SharpenOnly / Disabled) |
| `sharpen_strength` | 0–100 | 50 | PS2X_SHARPEN_STRENGTH | `CAS_Sharpness` |
| `brightness`, `contrast`, `saturation`, `gamma` | 0–100 | 50 | PS2X_BRIGHTNESS, …_CONTRAST, …_SATURATION, …_GAMMA | `ShadeBoost_*`; `ShadeBoost` is turned on only when one isn't 50 |
| `volume` | 0–100 | 100 | PS2X_VOLUME | (not PCSX2: raylib, see below) |

Defaults are the original look and full volume.

## Checked so far (chat, 27 Dec)

- The field names and types exist at our pinned PCSX2 commit d6579d87 (`pcsx2/Config.h`), and the OpenGL renderer has FXAA, shade boost and CAS (`GSDeviceOGL.cpp`). Their shaders (`common/fxaa.fx`, `opengl/shadeboost.glsl`, `opengl/cas.glsl`, `common/ffx_cas.h`) are in the folders setup.sh already copies.
- `gs_options_pcsx2.cpp` compiles (clang, syntax only) against PCSX2's headers at that commit with gs_pcsx2's include paths and defines.
- The tests pass under AddressSanitizer and UBSan.

## Important: sharpening needs a hook

PCSX2 applies FXAA and shade boost in `GSRenderer::Merge`, to `GetCurrent()`. That's the texture our bridge downloads in `readFrameAsync()`, so those two work just by setting the options. **CAS is different**: PCSX2 applies it in `GSRenderer::VSync`'s present step, which our bridge never runs. Without a hook, `sharpen = on` would do nothing. `sharpenForDownload()` is that hook.

## Integration steps (Deck)

1. **Settings file.** In the runtime patch, replace the body of `ps2ApplySettingsFile()` with `player_settings::apply();` (add `player_settings.cpp` to the runtime sources). The summary line gets longer; nothing else changes for the old keys. Check: the "[settings] … read; widescreen … upscale …" line still appears, and a settings.txt with only `widescreen = 16:10` behaves as in Beta 1.
2. **Graphics.** Add `gs_options.cpp` and `gs_options_pcsx2.cpp` to gs_pcsx2's library sources (bridge include path). In `pcsx2gs_bridge.cpp`:
   - `open()`: after the upscale block, before `EmuConfig.GS = config;`, call `gs_options::applyFromEnv(config);`.
   - `readFrameAsync()`: change `if (GSTexture *const current = g_gs_device->GetCurrent())` to `if (GSTexture *current = gs_options::sharpenForDownload(g_gs_device->GetCurrent()))`. SharpenOnly keeps the size, so nothing downstream changes.
   - `readFrame()` (the synchronous path) needs the same change if it's ever used with sharpening on.
3. **Volume.** In `ps2_audio_stream.cpp` (`Impl::start()`, after `LoadAudioStream` succeeds, line 181 at the pinned PS2Recomp commit), add `SetAudioStreamVolume(stream, volume / 100.0f);` with `volume` read from `PS2X_VOLUME` (0–100, default 100). raylib allows calling it again at any time, which is what the quick menu needs for live changes.
4. **Quick menu (later).** FXAA, shade boost and CAS read `GSConfig` every frame, so the quick menu can change them live by updating `EmuConfig.GS`/`GSConfig`.
5. **Measure** each option at 16:10 and 2x on World Tournament, Archipelago and the Dragon Universe overworld. Drop or restrict any that cost 60 fps. Expect CAS and FXAA to cost the most, since each is an extra full-screen pass.

## Launcher

The launcher's Settings screen will need the same keys (writing settings.txt). Not done here.

## Launcher side (done on beta2-prep, 27 Dec)

- `launcher/src/core/config.*`: the new keys, with the same validation as the game. They're written only when changed from the default (or already in the file), so Beta 1 style files stay as they were.
- Settings has a new **Graphics and sound** page (screenshots in `screenshots/`). 138 of 138 launcher tests passed (141 of 141 on 29 Dec, after dropping anisotropic).
- The game side is wired in on this branch since 29 Dec, so the page's options work. Not yet tried through the launcher itself.
- **Sound timing** (29 Dec, after xxDFWxx's listening test): "Steady (default)" or "Low delay", written as `sound_timing = steady` / `low_delay`. The launch option `PS2X_AUDIO_SYNC` still wins and also takes smooth200 (= steady), smooth150 and classic (= low_delay). Launcher tests 150 of 150, settings tests 113 of 113.
