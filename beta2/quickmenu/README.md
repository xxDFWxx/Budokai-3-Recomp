# Beta 2 prep: the quick-menu button logic

Written in chat on 2026-12-25. Not used by the game yet. Implements the decided combo: **hold Select (0.5 s) or press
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
