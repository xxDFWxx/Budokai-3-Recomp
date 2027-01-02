# Beta 3 prep: the slow-frame ("dip") recorder (chat, 29 Dec)

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

`0001-dip-recorder.diff`, for the runtime. Apply after the rest of the chain, in this order on a clean PS2Recomp
a25c97a: `patches/all-runtime-changes.diff`, `beta2/rumble/0001`, `beta2/quickmenu/0001`, `beta2/quickmenu/0002`,
`modloader/0001-mod-loader-runtime.diff`, `texturepacks/0002-runtime-settings-keys.diff`, then this. Checked: all seven
apply and reproduce exactly the tree that was built and tested.

## What it's for
Track A1 of the Beta 3 plan: the fight-start and mid-fight dips. Storage is ruled out; this shows where the time goes
in the second around each slow frame, so the next step is aimed rather than guessed.

## Using it
`PS2X_DIP_RECORDER=1` (and optionally `PS2X_DIP_MS=20` for a lower threshold; default 25 ms). Off by default; when off,
each measuring point costs one branch. Every frame slower than the threshold writes about 90 rows to the log (60 frames
before, 30 after), at most one dump every 2 s and 40 per run:

```
[dips] slow frame: 41.3 ms at 12.40 s. Rows: ms per host frame
[dips]  frame    dt  vbl ee_idle  ee_gs ee_vu1    iop   disc gs_idle underrun
[dips]    -60  16.7    1    10.0    0.0    0.5    1.0    0.0     8.0        0
...
[dips] >   +0  41.3    0     0.0   22.0    3.0    2.0    0.0     0.5        1
```

- `dt` host frame time; `vbl` PS2 vblanks in that frame (0 = the game fell behind).
- `ee_idle` the game thread waiting for its next event (spare time); `ee_gs` waiting for the GS worker (its queue was
  full); `ee_vu1` waiting for the VU1 thread (only the waits that weren't instant); `iop` running the IOP; `disc` disc reads.
- `gs_idle` the GS worker waiting for work; the rest of its frame it was drawing.
- `underrun` the sound device ran dry.

How to read it: a slow frame with `ee_gs` high and `gs_idle` near 0 means the drawing side is the bottleneck (shader
compiles, uploads, big draws); `ee_idle` near 0 and `ee_gs`/`ee_vu1` low means the game's own code (or `iop`/`disc`)
used the time; `ee_vu1` high points at the VU1 thread.

## Checked in chat
- `test_dip_recorder.cpp`: 40 of 40 under ASan/UBSan (ordinary frames never dump; the dump waits for the 30 frames
  after; exact window and columns; no second dump within 2 s; the 40-dump cap and its closing line).
- PS2Recomp's tests: 548 of 550 with the recorder off and with `PS2X_DIP_RECORDER=1` (same 2 MPEG failures as without
  the patch).
- Not checked: the real game, and how much the measuring itself costs when on (expected small: a clock read at each
  wait that actually waits, and once per IOP run).

## For the Deck (after Beta 2 ships)
Build with the chain, then `PS2X_DIP_RECORDER=1 PS2X_PERF_LOG=1` through the fights that dip (World Tournament start,
Mountains, Archipelago intro), and send the `[dips]` blocks back to chat.

## Second trigger: the game falling behind (2 Jan, after the first Deck run)

The first Deck runs showed 5-second windows at 56.6-58 vblanks/s, two of them with a sound gap, where every picture was on time
(60.0 pictures/s): the game itself ran slow and no frame was over the limit, so nothing was recorded. The recorder now
also writes a block when the game is 2.5 or more vblanks short over 20 frames: `[dips] game behind: 3.1 vblanks short
over 20 frames at ...`, with the same rows. An ordinary 0-then-2 wobble doesn't trigger it (tested), nor does a long
frame the game catches up from.

## Deck results (2 Jan, 16:10 at 2x)

- **Game behind** (11 blocks in 3 Tournament and 3 HTC runs, at the fight's start and again about 40 s in): the game
  thread has almost nothing to spare. Average share of the worst 0.6 s: the game's own code 42%, waiting for the VU1
  thread 30%, IOP (sound, pad, disc) 17%, spare 11%, waiting for the GS worker 0%, disc 1%. The GS worker was busy 40% of the time.
  So these dips are on the CPU side (game code and VU1 together), not drawing and not storage.
- **Slow pictures**: one 60-99 ms picture per fight, from the vibration search (fixes/README.md, 0002); gone after the fix.
- Test scripts that take screenshots cause 25-35 ms pictures of their own: measure with screenshots off.
