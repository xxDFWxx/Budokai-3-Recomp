# Beta 3 fixes

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

## 0001: a stop request could fail to wake a paused game (runtime)

Found 31 Dec while running the tests: the Beta 2 pause test "busy guest code stops at a checkpoint and resumes" hung
in 26 of 60 runs on its own (it ends by quitting while paused). `EeScheduler::requestStop()` set its flag and woke the
waiting thread without taking the lock the waits use, so a stop that arrived between the waiter checking the flag and
going to sleep woke nobody, and the game thread waited for ever. `requestPause()` already took the lock.

- Fix: set the flag under `m_eventMutex` (nothing calls `requestStop()` while holding it; checked every caller).
- After the fix: 0 hangs in 60 runs; full runtime tests 557 of 559 (the 2 known movie-decoder failures).
- Also: `PS2X_TEST_SUITE=<name>` runs one test suite alone (MiniTest), used to repeat this one quickly.

**Effect on Beta 2 players:** very unlikely to be seen. The quick menu's Quit happens after the game has been paused
for a while, so the game thread is already asleep and is woken; and the game asks to stop a second time as it closes,
which would wake it even if the first was missed. The same race on an ordinary window close would need two misses
microseconds apart. So it doesn't block Beta 2. The patch applies on Beta 2's runtime on its own, if a 2.1 is ever made.

## 0002 (folded in only): the first vibration held up the picture (runtime, 2 Jan)

Found on the Deck with the dip recorder: one 60-99 ms picture per fight, always at the first hit, right at the log's
`[rumble] using ...` line (12 of 14 fight runs). The first time the game vibrates, `host_rumble::pump()` opened every
input device on the render thread to ask whether it can vibrate; the kernel takes 4-12 ms to close each one (measured),
and the Deck has about eight. With no such controller it looked again every 5 seconds. Beta 2 has this too.

- Fix (`host/host_rumble.cpp`, in `patches/all-runtime-changes.diff`): the search runs on its own thread and a later
  frame picks up the answer. The very first buzz can start up to a tenth of a second late; nothing else changes.
- `test_rumble_search.cpp`: with a search that takes 300 ms, the slowest `pump()` is under 1 ms; no search before the
  game vibrates; no second search straight away when none is found. Clean under ASan/UBSan and TSan.
