# Beta 2 prep: vibration (rumble)

Written in chat on 2026-12-24. Not used by the game yet. **Test on the Deck first**, then wire it in.

## Why this exists
The game uses raylib on GLFW, and GLFW has no rumble at all. This talks to Linux force feedback directly (`FF_RUMBLE`
on `/dev/input/event*`), so no new library is needed. On the Steam Deck there are no rumble motors: the touchpad haptics
play rumble effects (lighter than a DualShock, felt most with thumbs on the trackpads). The kernel's hid-steam driver
and Steam's virtual Xbox pad both accept `FF_RUMBLE`.

## Files
- `rumble.h/.cpp`: find a device that can rumble, pick one, send effects. Each effect lasts 250 ms unless refreshed,
  so a crash or pause never leaves it buzzing.
- `rumble_test.cpp`: lists the devices and plays four test buzzes.
- `test_mapping.cpp`: checks the DualShock 2 → Linux mapping and device choice (passes in chat; no devices there).

## Step 1: does the Deck buzz? (about 2 minutes)
```
g++ -std=c++17 -O2 rumble.cpp rumble_test.cpp -o rumble_test     # or zig c++
./rumble_test --list                                              # which devices, and can we write to them?
./rumble_test                                                     # four buzzes: half, full, small, both
```
Do it twice: once from Desktop Mode (Konsole), and once in Game Mode, started as a non-Steam game so Steam's virtual pad
exists. Note the device names `--list` prints in each mode (the virtual pad's exact name is what `pick_device()` looks
for: "X-Box 360" or "Steam Virtual"). If nothing is writable, check the permissions on `/dev/input/event*` (Steam normally
gives the active user access to its virtual pad).

## Step 2: the game's side (Deck to investigate)
- The PS2 game turns the motors on with libpad's "act direct" call: 6 bytes per pad, after `padSetActAlign` maps them.
  For Budokai 3, expect byte 0 = small motor (0 or 1) and byte 1 = large motor (0-255); confirm from the game's
  `padSetActAlign` call.
- Find where our runtime handles the libpad calls (the pad emulation behind `PS2X_DECK_PAD`). Catch the act-direct values
  there, call `from_dualshock2(small, large, strength)` and `Rumble::set()`, and call `Rumble::tick()` once per frame.
- Choose the device with `pick_device(list_rumble_devices(), <raylib's GetGamepadName(0)>)`.
- Settings: `rumble = on/off` and a strength (0-100%) in settings.txt and the launcher's Settings; Steam's own
  "Game rumble" switch also applies on the Deck.
