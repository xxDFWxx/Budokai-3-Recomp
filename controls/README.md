# Beta 3: button remapping (A5)

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

Two parts, both stored in the game's `settings.txt` (and changeable with launch options, like the other settings):

- **Button swap**, for every input: the Steam Deck's own controller, Steam's or another gamepad, and the keyboard.
  `button_<name> = <name>` says which PS2 button that button gives (`button_cross = square`). Default: each button
  gives itself. It's applied to what the game receives, after the quick menu has looked at the real buttons, so
  holding Select still opens the quick menu whatever Select is swapped to. Names: up, down, left, right, cross,
  circle, square, triangle, l1, r1, l2, r2, start, select, l3, r3.
- **Keyboard keys**: `keys_<name> = <keys>`, up to 4 key names with spaces between, or `none`. The defaults are the
  Beta 1/2 keys exactly (X/Space = Cross, C/Escape = Circle, Z/Keypad 0 = Square, V/Keypad 1 = Triangle, Q = L1,
  E = R1, Left Shift = L2, Right Shift = R2, Enter/Keypad Enter = Start, Tab = Select, arrows and WASD).

On the Steam Deck, Steam Input can already remap the Deck's controls. This works on top of that, inside the game,
and also for players on other PCs and controllers.

## Pieces

- Runtime: `0001-runtime-button-remapping.diff`, after `gamefiles/0001`. New `host/controls.{h,cpp}`; the pad code's
  keyboard table now comes from it; `player_settings` gains the 32 keys (only changed ones appear in the summary
  line, then "controls default" or "controls changed (N)"); a `[controls]` log line lists any swap or key change.
- Launcher (on the branch): Settings > Controls. Left/right on a button row cycles what it gives; A on a keyboard row
  then a key sets that key (Backspace = no key; B or a click cancels). "Reset controls" puts everything back.
  Settings rows are now looked up by name, so adding a row no longer means renumbering.

## Tested here (31 Dec)

- Runtime tests 554 of 556 (the 2 known movie-decoder failures); 5 new: no swap by default, swaps both ways and
  many-to-one, the default keyboard layout is exactly the old one (all 23 keys), key-list rules, the settings keys.
- The Beta 2 settings tests against the changed settings reader: 1180 of 1180.
- Launcher tests 281 of 281 with ASan/UBSan (29 new for controls). A file written by the launcher with 10 control
  changes is read by the game's reader with no messages.
- Screenshots: `screenshot-buttons.png`, `screenshot-keys.png`.

## Still to check on the Deck

- In a fight: swap Cross and Square, check they swap; hold Select, check the quick menu still opens.
- With the Deck's controller read directly (Desktop Mode, outside Steam) and through Steam (Game Mode).
- A keyboard key change from Desktop Mode.

## Deck results (2 Jan, keyboard)

Cross and Square swapped both ways in a fight (pad trace, and Goku punched on Cross); holding Select still opened the
quick menu with `button_select = start`, and a tap paused the game; `keys_cross = j` worked and X then did nothing. The
launcher showed all of them and Reset controls cleared them. Still to check by hand: the Deck's own buttons.
