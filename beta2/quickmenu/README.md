# Beta 2 prep: the quick-menu button logic

Written in chat on 2026-12-25. In the game since 8e2374a (31 Dec): `0001` and `0002` are in
`patches/all-runtime-changes.diff`, `0003` in `gs_pcsx2`. The reopen fix (1cc0ad3) is only there, not in `0002`. Implements the decided combo: **hold Select (0.5 s) or press
Select+Start** opens the settings panel, and **a quick tap of Select still reaches the game** ("SELECT : Help").

- `QuickMenuCombo::update(raw, now_ms)` takes the pad's buttons each frame and returns what the game should see, plus
  `open_panel` on the frame the panel should open.
- Select alone is held back until it's clear whether it's a tap (then forwarded, for at least as long as it was held)
  or a hold (panel). Select pressed together with another button is a chord and goes straight to the game. No other
  button is ever delayed.
- After the panel closes, call `panel_closed()`: the game sees nothing until every button is let go, so the B press
  that closed the panel doesn't also reach the game.
- `enabled = false` passes everything straight through (for a Settings switch, or players who use Select a lot).
- `test_quickmenu.cpp` covers tap, hold, Select+Start in either order, chords, other buttons undelayed, no leak after
  closing, switched off, and a long tap. Clean under ASan/UBSan.

## For the Deck
- Put it between the runtime's pad reading and what it hands the game (the libpad emulation), for player 1.
- Check the phantom Start issue first (the button test): a stray Start while Select is held would open the panel.
- The panel itself: drawn with ImGui over the game (the runtime's debug UI build already has raylib/rlImGui). While
  it's open, either give the game no input (Burst Limit's way) or pause the game's threads and audio if the runtime
  can do that cleanly; pausing is better in a fight. Investigate and report which.

## The pause code (chat, 29 Dec): `0001-quickmenu-pause.diff`

Implements PAUSE-DESIGN.md steps 1–3. Apply it after `patches/all-runtime-changes.diff` **and** `beta2/rumble/0001-rumble-wiring.diff`,
since it turns vibration off. The three apply in that order to a clean PS2Recomp a25c97a (checked).

- **Scheduler** (`EeScheduler::requestPause(bool)`, `isPaused()`): the executor holds at the top of its loop, the next time
  it gets back from guest code, so nothing is mid-instruction. All three idle waits (`waitForEvent`'s two and the vblank
  pacing wait in `processDueDeadlines`) now wake for a pause, and `processPendingEvents` no longer clears a pending pause.
  On resume, every timed event (vblanks, alarms) moves later by the time spent paused, so nothing fires in a burst. Stop
  (quit) wakes the pause too.
- **`PS2Runtime::setGamePaused(bool)` / `isGamePaused()`**: the one call the menu needs. Pause order: the game's pad input
  goes neutral, the sound device plays silence (the sound ring is left untouched, so it carries on from the same place
  with no underrun), vibration off, then the EE holds. Resume is the reverse. One `[pause]` line in the log each way.
- **Test aid**: `PS2X_PAUSE_TEST=3000,10000` pauses for 3 s every 10 s and logs how long the game took to reach each
  pause (`[pause-test] #N reached the pause in X ms (worst Y ms)`), or a WARNING if it never did. `PS2X_PAUSE_LOG=1`
  adds the scheduler's own lines.

Not in this patch: the panel itself, and wiring `QuickMenuCombo` into the pad path. Those go on top and call
`setGamePaused(true)` on `open_panel`, `setGamePaused(false)` then `panel_closed()` on close.

### Checked in chat
- PS2Recomp's own test program, built with the three patches (FFmpeg off): **547 of 549 pass**. The 2 failures are the
  two `sceMpegGetPicture` tests, which fail the same way without these patches (checked by building both ways).
- Three new tests (`ps2xTest/src/ps2_pause_tests.cpp`, in the patch), all pass: busy guest code stops within 100 ms and
  runs nothing while paused, then resumes; an idle game (sleeping guest thread) pauses at once; quitting while paused
  ends cleanly; repeated or early calls are harmless.
- Not checked: the real game. The deadline shift on resume (alarms, vblanks) has no automated test, and risk 2 of the design
  (host-side waits on the IOP during loading or saving) can only show up in the game.

### For the Deck
1. Build with the three patches. With `PS2X_PAUSE_TEST=3000,10000 PS2X_PERF_LOG=1`, play through a fight, Dragon
   Universe flight, a movie, a loading screen and a memory-card save. Look for `WARNING` lines, the worst
   time-to-pause, any audio underruns just after a resume, and the frame rate in the second after each resume.
2. Overnight: the same setting in the usual drive.py soak (about 3,000 pauses in 8 hours). No crash, no freeze, VU1
   checks clean.

## The panel (chat, 29 Dec): `0002-quickmenu-panel.diff` and `0003-gs-bridge-live-graphics.diff`

Apply order on a clean PS2Recomp a25c97a: `patches/all-runtime-changes.diff`, `beta2/rumble/0001-rumble-wiring.diff`,
`0001-quickmenu-pause.diff`, `0002-quickmenu-panel.diff` (checked: all four apply and match what was tested). `0003` is for
this repo's `gs_pcsx2/bridge` and needs `0002` in the runtime: without it the game won't link, so the two go in together.

- **Opening:** hold Select for half a second, or press Select+Start. A quick tap of Select still reaches the game
  (its Help). Player 1's buttons go through `QuickMenuCombo` at the end of `PSPadBackend::readState`. `PS2X_QUICKMENU=off`
  turns the menu off (Select goes straight to the game).
- **While open:** the game is paused (`setGamePaused`). The panel reads the pad itself on the render thread
  (`ps2HostButtonsDown()`, the same Deck controller / gamepad / keyboard reading as the game's, moved into one
  function, without touching the game's latched presses). Up/Down move, Left/Right change (held = repeat), A selects,
  B / Start / Select close. The button that opened the menu does nothing until it's let go. Closing: the game sees no
  buttons until every button is let go.
- **Rows:** Back to the game; Volume, Vibration, Vibration strength (change at once); Sharpening, its strength, FXAA,
  Brightness, Contrast, Colour strength, Gamma (applied at once, but the paused picture is the last frame drawn, so they
  show when you go back to the game); Sound timing, Picture shape, Resolution ("next start"); Quit the game (press A
  twice). Same keys, words and defaults as settings.txt and the launcher.
- **Saving:** only the settings the player changed, written into settings.txt on close (its other lines and comments
  stay as they were; written to a new file and renamed over, so a crash can't leave half a file). A launch option for an
  untouched setting stays a launch option.
- **Graphics live:** `0003` adds `gs_options::liveSet` (the hook) and `applyPendingLive()`, run at the top of
  `readFrameAsync` on the GS worker thread, which is also the thread that draws, so `GSConfig` is only changed there.
  If the hook isn't registered, those rows say "(next start)" instead.
- **Look:** drawn with raylib over the game picture in the launcher's colours, scaled to the window. Font: `B3_FONT`, then
  the usual Noto/DejaVu/Liberation paths, then raylib's built-in font. Screenshots: `screenshot-*.png` (from
  `harness/`, a stand-in picture, not the game).

### Checked in chat
- Panel model tests (`test_panel.cpp`): 34 of 34 under ASan/UBSan (open-button ignored until released, moving and
  wrapping, held repeat, choices, quit twice, close buttons, settings.txt writing with comments, duplicates, unknown keys).
- PS2Recomp's test program with all four patches: 547 of 549, the same 2 MPEG failures as without them; the pad input
  tests pass after the pad-reading refactor.
- The panel drawn in the harness (screenshots).
- **Update (29 Dec, later):** `0003` now compiles against PCSX2 at d6579d87 (clang, as setup.sh builds it), and the
  renderer's self-test passes with it. The hook is declared weak, so the renderer's own test programs link without the
  runtime. From PCSX2's code: FXAA and shade boost are read from `GSConfig` every frame and their shaders are made when
  the renderer starts, so switching them on mid-game should work; CAS is also read every frame.
- **Not checked:** whether those changes actually show mid-game (needs the real game), the menu in the real game, the Deck's own controller path (hidraw), and the phantom
  Start question from the button test.

### For the Deck
1. Apply the four runtime patches and `0003`, build, and start the game with the menu screenshot aid:
   `PS2X_QUICKMENU_SHOT=/tmp/qm.png PS2X_QUICKMENU_SHOT_AT=40` (opens the menu once at 40 s, saves a screenshot,
   closes it). Check the log for `[quickmenu] open` / `closed` and `[pause]` lines.
2. In a fight: hold Select. The fight freezes, the menu shows. Change Volume (should change at once once you go back),
   Vibration off, Sharpening on and Brightness 60, go back: check each took effect and the log shows
   `[pcsx2gs] player graphics (quick menu)`. Restart the game: the values should still be set (settings.txt).
3. Tap Select in a fight: the game's Help should open as before, with no menu.
4. Then the player's checkpoint (beta2-plan.md): the quick menu mid-fight on Game Mode.

### Checked on the Deck (31 Dec)
- In a fight (8e2374a): hold Select opens the menu and pauses; volume and brightness change live and are saved; a tap doesn't
  open it. On the main menu a tap still opens Help.
- Reopening (1cc0ad3): volume 90 saved, shown as 90 at the second opening; brightness 55 then added; both in settings.txt;
  a third opening showed both and put them back. Panel tests 39 of 39.
- Pause soak (8e2374a), 48 min of movie, loading, save, fights and Dragon Universe flight: 282 pauses, at most 16 ms to pause, no
  warnings, freezes or crashes. Sound gaps were no more common after a resume than elsewhere.
- Keyboard tests of a held key need `PS2X_DECK_PAD=1` (the default). `PS2X_QUICKMENU_SHOT` saves a black picture in the
  game's working folder: test aid only, not fixed.
- Not checked: Game Mode, and the Deck's own controller path (hidraw).
- Restore defaults (f01e297): volume 90 and brightness 55 saved, then A twice: the log says "defaults restored (6 setting(s) changed)", and settings.txt has
  volume 100 and brightness 50. Picture shape (4:3) and resolution (1x) go back too, at the next start. Panel tests 49 of 49.
