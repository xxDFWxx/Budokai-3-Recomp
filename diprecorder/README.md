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
