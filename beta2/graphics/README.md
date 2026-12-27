# Beta 2 prep: graphics, colour and volume settings

Chat-side prep for Beta 2 items 3 and 4 (see the project's beta2-plan.md). Nothing here is wired into the game yet.

## What's here

| File | What it is |
|---|---|
| `player_settings.h/.cpp`, `player_settings_resolve.inl` | settings.txt reader, table-driven. Replaces the two-key table in `ps2ApplySettingsFile()` (patches/all-runtime-changes.diff). Same names, choices, defaults, environment variables and precedence for `widescreen` and `upscale`. |
| `gs_options.h/.cpp`, `gs_options_read.inl` | Turns the environment variables into plain values, plus a log line. No PCSX2 needed. |
| `gs_options_pcsx2.h/.cpp` | The two PCSX2-facing calls: `applyFromEnv(config)` and `sharpenForDownload(tex)`. |
| `test_graphics_settings.cpp` | 110 checks: the old keys unchanged, defaults, ranges, choices, messages, launch-option precedence, the values handed to PCSX2. |

## New settings.txt keys

| Key | Values | Default | Environment variable | PCSX2 field (pinned d6579d87) |
|---|---|---|---|---|
| `fxaa` | off, on | off | PS2X_FXAA | `FXAA` |
| `sharpen` | off, on | off | PS2X_SHARPEN | `CASMode` (SharpenOnly / Disabled) |
| `sharpen_strength` | 0–100 | 50 | PS2X_SHARPEN_STRENGTH | `CAS_Sharpness` |
| `anisotropic` | off, 2, 4, 8, 16 | off | PS2X_ANISOTROPIC | `MaxAnisotropy` |
| `brightness`, `contrast`, `saturation`, `gamma` | 0–100 | 50 | PS2X_BRIGHTNESS, …_CONTRAST, …_SATURATION, …_GAMMA | `ShadeBoost_*`; `ShadeBoost` is turned on only when one isn't 50 |
| `volume` | 0–100 | 100 | PS2X_VOLUME | (not PCSX2: raylib, see below) |

Defaults are the original look and full volume.

## Checked so far (chat, 27 Dec)

- The field names and types exist at our pinned PCSX2 commit d6579d87 (`pcsx2/Config.h`), and the OpenGL renderer has FXAA, shade boost and CAS (`GSDeviceOGL.cpp`). Their shaders (`common/fxaa.fx`, `opengl/shadeboost.glsl`, `opengl/cas.glsl`, `common/ffx_cas.h`) are in the folders setup.sh already copies.
- `gs_options_pcsx2.cpp` compiles (clang, syntax only) against PCSX2's headers at that commit with gs_pcsx2's include paths and defines.
- The tests pass under AddressSanitizer and UBSan.
- Not built into the game, not run on the Deck, nothing measured.

## Important: sharpening needs a hook

PCSX2 applies FXAA and shade boost in `GSRenderer::Merge`, to `GetCurrent()`. That's the texture our bridge downloads in `readFrameAsync()`, so those two work just by setting the options. **CAS is different**: PCSX2 applies it in `GSRenderer::VSync`'s present step, which our bridge never runs. Without a hook, `sharpen = on` would do nothing. `sharpenForDownload()` is that hook.

## Integration steps (Deck)

1. **Settings file.** In the runtime patch, replace the body of `ps2ApplySettingsFile()` with `player_settings::apply();` (add `player_settings.cpp` to the runtime sources). The summary line gets longer; nothing else changes for the old keys. Check: the "[settings] … read; widescreen … upscale …" line still appears, and a settings.txt with only `widescreen = 16:10` behaves as in Beta 1.
2. **Graphics.** Add `gs_options.cpp` and `gs_options_pcsx2.cpp` to gs_pcsx2's library sources (bridge include path). In `pcsx2gs_bridge.cpp`:
   - `open()`: after the upscale block, before `EmuConfig.GS = config;`, call `gs_options::applyFromEnv(config);`.
   - `readFrameAsync()`: change `if (GSTexture *const current = g_gs_device->GetCurrent())` to `if (GSTexture *current = gs_options::sharpenForDownload(g_gs_device->GetCurrent()))`. SharpenOnly keeps the size, so nothing downstream changes.
   - `readFrame()` (the synchronous path) needs the same change if it's ever used with sharpening on.
3. **Volume.** In `ps2_audio_stream.cpp` (`Impl::start()`, after `LoadAudioStream` succeeds, line 181 at the pinned PS2Recomp commit), add `SetAudioStreamVolume(stream, volume / 100.0f);` with `volume` read from `PS2X_VOLUME` (0–100, default 100). raylib allows calling it again at any time, which is what the quick menu needs for live changes.
4. **Quick menu (later).** FXAA, shade boost and CAS read `GSConfig` every frame, so the quick menu can change them live by updating `EmuConfig.GS`/`GSConfig`. Anisotropic filtering may need the texture cache cleared or a renderer reopen to apply; test before promising it live.
5. **Measure** each option at 16:10 and 2x on World Tournament, Archipelago and the Dragon Universe overworld. Drop or restrict any that cost 60 fps. Expect CAS and FXAA to cost the most, since each is an extra full-screen pass.

## Launcher

The launcher's Settings screen will need the same keys (writing settings.txt). Not done here.

## Launcher side (done on beta2-prep, 27 Dec)

- `launcher/src/core/config.*`: the new keys, with the same validation as the game. They're written only when changed from the default (or already in the file), so Beta 1 style files stay as they were.
- Settings has a new **Graphics and sound** page (screenshots in `screenshots/`). 33 new launcher tests; 138 of 138 pass, and the app builds.
- **Don't ship this page before the game side is wired in:** until then the options are saved but do nothing in the game.
- The sound-sync switch (`PS2X_AUDIO_SYNC`, see beta2/audio) is deliberately not in the launcher yet. It's a test switch until xxDFWxx has listened to it.
