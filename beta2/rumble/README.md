# Beta 2 prep: vibration (rumble)

Written in chat on 2026-12-24; **wired into the game in chat on 2026-12-29** (`0001-rumble-wiring.diff`, below). In `patches/all-runtime-changes.diff` since 8e2374a (31 Dec).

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


## The wiring patch (chat, 29 Dec): `0001-rumble-wiring.diff`

Applies on top of `patches/all-runtime-changes.diff` (checked against PS2Recomp a25c97a). Budokai 3 uses libpad's
`scePadSetActAlign` / `scePadSetActDirect` (both in `config/budokai3_ee_v6.toml`), not libvib.

- `Kernel/Stubs/Pad.cpp`: the two calls now read the game's six actuator bytes and hand them to `host/host_rumble`.
  The align table is kept per port, as libpad does; only player 1 (port 0) drives the controller.
- `host/host_rumble.*`: works out small motor (on/off) and large motor (0-255) from the align table, then the render
  thread applies it once a frame (`pump()` after `EndDrawing()`), so the game thread never touches `/dev/input`.
  - The device is opened the first time the game actually vibrates, chosen with `pick_device()` and raylib's gamepad
    name; if none, one line in the log and the game carries on. It looks again every 5 s (controller plugged in later)
    and drops a controller that goes away.
  - Vibration stops if the game stops reading the pad for 500 ms (freeze, long load), and `setPaused(true)` holds it off
    (for the quick menu). The effect itself also runs out after 250 ms unless refreshed, so a crash can't leave it buzzing.
  - Settings: `rumble = on|off` (default on) and `rumble_strength = 0-100` (default 100) in settings.txt, as
    PS2X_RUMBLE / PS2X_RUMBLE_STRENGTH. The launcher's Graphics and sound screen has Vibration and Vibration strength.
  - Test aids: `PS2X_RUMBLE_TRACE=1` logs every motor change; `PS2X_RUMBLE_DEV=/dev/input/eventN` forces a device.
- `rumble.*` copied unchanged into `ps2xRuntime/src/lib/host/`.

Checked in chat: `Pad.cpp`, `ps2_runtime.cpp`, `player_settings.cpp`, `host_rumble.cpp` and `rumble.cpp` compile
(g++, C++20, -Wall, no warnings); `test_host_rumble.cpp` 11/11 (align decoding, off/paused/stale rules, strength, no-device
path); settings reader 143/143; launcher 194/194. **Not checked:** a full game build, and whether the Deck buzzes and how it
feels (no controller here).

### For the Deck (about 30 minutes plus 2 minutes of play-testing)
1. Step 1 above (`rumble_test`), Desktop Mode and Game Mode. If nothing buzzes in either, stop: Beta 2 ships without
   vibration and this patch stays out.
2. Apply `0001-rumble-wiring.diff` on top of the runtime changes, build the game with `PS2X_RUMBLE_TRACE=1`, and start a
   fight. Check the log shows `[rumble] using ...` and motor changes on hits and supers.
3. The player, in Game Mode: a fight with Vibration on, then at strength 50, then off. Does it feel right, too strong,
   too weak, or annoying? If it's unpleasant at any strength, set the default to `off` (one line in
   `player_settings.cpp` and `launcher/src/core/config.h`).
4. If good: fold the patch into `patches/all-runtime-changes.diff` and record the results here.

Note: the launcher's two Vibration rows are already on beta2-prep. If vibration is dropped, remove the rows (two lines in
`game_option_rows()` in `launcher/src/core/config.cpp`).

### Checked on the Deck (31 Dec, build 8e2374a)
- In a 1P vs COM fight the log shows `[rumble] using Microsoft X-Box 360 pad 0 (...)` and both motors following the hits.
- COM vs COM fights never vibrate: the game skips fighters without a controller. Test with a human player.
- Not checked: how it feels, and Game Mode (the player's test).
