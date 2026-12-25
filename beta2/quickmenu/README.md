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
