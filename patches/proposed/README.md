# Proposed runtime fixes

**Decided (maintainer, 29 Dec 2026):** 0008 is taken: it is now part of `../all-runtime-changes.diff` (Beta 2); don't apply it
again. 0009 is skipped (Budokai 3 never uses that path) and 0010 is skipped (no gain); the generator option
`VU1_S3_HORIZON` stays off. The files stay here for reference. The text below is from before the decision.

Found on 2026-12-25 by comparing our runtime with upstream PS2Recomp (commits after our base a25c97a) and with
the runtime patch series vendored by TheSlackbringer/dbziw-recomp (GPL-3.0). Each patch applies on top of
`../all-runtime-changes.diff`, on PS2Recomp a25c97a. 0008 and 0009 compile (syntax check only); 0010 was built and tested here (see below). None has been built
into the game or run in it yet: the Deck tests them first, and they join `all-runtime-changes.diff` only if the
checks pass.

**Re-checked on the alpha-2 runtime** (after main was merged into the launcher branch, fcc4979): all three apply
together and build into a full ps2_runtime (so 0008 and 0009 now compile for real, not just a syntax check);
0010's lockstep results are the same there: 1,152,039 runs 0 mismatches, self-test 131 flagged, horizon off 3.

**Deck results (2026-12-26 overnight):** each patch built alone; job hashes match in Tournament. 0008 and 0009: no
effect seen in play (no unaligned LQ/SQ; the only UNPACK format used was V4-32, so 0009 never runs). 0010: full
suite clean, but the 7 known cycle cases remain: they are in the native passes, not stage 2/3, so the write horizon
is not their cause; S2ANY and slots gave no visible speed gain. Full suites for 0008/0009 not run yet. None of
the three is in Beta 1.

## 0008-lq-sq-force-16-byte-alignment.diff
- Port of upstream PS2Recomp a4dabd4 (#400). The EE ignores the low 4 bits of the address on LQ and SQ
  (128-bit loads and stores). Our runtime read and wrote the exact unaligned bytes on the fast path, and the
  slow path threw an exception.
- Why we looked: chat found a function using the MTSAB + LQ + QFSRV pattern that relies on this and named it
  `dmaRefImage` (0x104BE8). **Correction (Deck, 2026-12-26): 0x104BE8 has no LQ or SQ; the realigning code is the
  movie decoder just after it, and it is given aligned addresses.** The Deck's census (Tournament, Practice, DU
  overworld) saw no unaligned LQ/SQ at all, so 0008 changes nothing seen in play so far.
- Includes upstream's unit tests (ps2xTest/src/ps2_memory_tests.cpp).

## 0009-vif1-unpack-v4-5-bit-positions.diff
- VIF1 UNPACK V4-5 (16-bit 5:5:5:1 colours) stored the raw 0-31 fields instead of expanding them
  (R, G, B << 3; A << 7), so such colours came out 8x too dark. The same fix is in dbziw-recomp's patch
  0007 (from Voicedrew11/holyland) and matches PCSX2. Only matters if Budokai's data uses V4-5.

## 0010-vu1-write-horizon-generic-stage2-hazard-slots.diff
Applies after all-runtime-changes.diff (with or without 0008/0009). Three parts, each with its own switch:
- **Write horizon (fix, on by default; PS2X_VU1_S2HORIZON=0 turns it off).** At the end of a program the
  interpreter keeps the clock running until every queued VF/VI/ACC write has landed. Stage 2 writes them at
  issue and did not count them, so a program whose last in-flight write sets no flags ended 1-2 cycles early.
  Stage 2 now records each write's landing cycle (same latency and conditions as the interpreter's queue) and
  flushPipelines waits for it. This is the same stage-2 code our translated programs use, so it may explain
  some of the known 1-2 cycle cases. **Stage 3 (vu1_s3.py's generated code) is not covered yet:** it needs the
  same landing note for the writes it makes. **Update (chat, later on 2026-12-25):** stage 3 now has it as a
  translator option, `VU1_S3_HORIZON=1` when running scripts/vu1_aot.py (needs 0010 applied; default off, and
  with it off the generated files are byte-identical to before, so nothing rebuilds). Tests with all 119
  translated programs built in (clang, no LTO): offline test, 300 random states per entry, 99,300 runs, 0
  mismatches; sliced harness, 299,066 runs (7.3 million translated pairs), 0 mismatches with the horizon fix on
  and off. So on Budokai's real programs stage 3 doesn't hit the early end (they end on flag-setting writes).
  With VU1_S3_HORIZON=1 on six main programs (practice_top, set_a4bd7311, set_cd4861d0, set_f727afbf,
  set_caf66abb, set_ddd3aa2d): 24,000 offline runs and 299,066 sliced runs, 0 mismatches. Turn it on only if
  the known cycle cases turn out to be program ends with a flagless write in flight.
- **Generic stage 2 (opt-in, PS2X_VU1_S2ANY=1).** VU1 code that is not in the translated list (the case that
  once dropped the rocky stage to ~15 vblanks/s) runs through the same stage-2 pair as translated code
  instead of the queue-everything interpreter loop.
- **Hazard slots (opt-in, add "slots" to PS2X_VU1_FAST, e.g. PS2X_VU1_FAST=pipe,deps,float,commit,slots).** Each
  decoded pair's hazard check is a precomputed list of the ready-table entries it reads, kept in a side table
  (no change to ps2_vu1.h, so no game rebuild). The reference path keeps the original loops.
- Ideas from dbziw-recomp's interpreter patch (results written at issue, hazard slots carried per decoded
  pair); written fresh for our code, nothing copied.

Tested in the chat workspace with tests/vu1_s2any_test.cpp (Budokai's own VU1 microcode from the executable,
72 code images, 1,909 entry points, random states as in the runtime's offline test, a quarter of runs cut
short and resumed in slices). Every run is checked by the runtime's own PS2X_VU1_DIFF=arch against the exact
interpreter:
- before the horizon fix: 131,587 runs, 3 mismatches (all: cycles 1 short at program end, same end pc);
- with all three parts: 131,587 runs 0 mismatches; 1,152,039 runs 0; 6,821,970 runs 0;
- PS2X_VU1_DIFF_SELFTEST=1: 131 mismatches flagged in 131,587 runs (the check sees the new path).
Speed on the same random states (ns per pair, lower is better, 3 runs each): interpreter 82; with slots 77;
generic stage 2 70; generic stage 2 with slots 65. Random states are full of edge values, which inflates the
exact-flag work, so in-game gains may differ; the Deck's PS2X_VU1_STATS will show.

Build the test (in the PS2Recomp tree with our patches, after building ps2_runtime; flags as for
ps2_vu1_core.cpp): `g++ <those flags> -I<runtime>/src/lib/vu -I<runtime>/src/lib vu1_s2any_test.cpp
vu1_s2any_test_stubs.cpp libps2_runtime.a libps2_iop.a libraylib.a -lGL -lX11 -lpthread -ldl -lm -lrt`, then
`PS2X_VU1_S2ANY=1 PS2X_VU1_DIFF=arch ./a.out <path to SLUS_209.98> 8` (check) or `... 4 time` (speed), or
`PS2X_VU1_OFFLINE_TEST=300 PS2X_VU1_DIFF=arch ./a.out <path to SLUS_209.98> 1 offline` (the runtime's own offline
test over the translated programs, when they are built in). It reads
the player's executable at run time; nothing from the game is in the test.

## Checked and not needed
- dbziw 0020 (re-anchor every late VBlank): ours already re-anchors a VBlank that is more than a period late
  and catches up smaller delays within one period, which keeps the long-run rate at 60. No change.
- VU1 EFU opcode numbers (ERSQRT/ESIN/EATAN/EEXP): already right in our base.
- CVT.W.S truncation: we already fixed it ourselves (2026-12-16, in all-runtime-changes.diff).
- VU1 RSQRT with a zero radicand and the EATAN constant: the game's VU1 microcode in the executable has
  no RSQRT or EFU instructions (scan of 240 MPG chunks: only DIV, 410 times). Microcode loaded from
  data files was not scanned.
- IOP ReleaseWaitThread fix (upstream d21b8ac): no game module imports it. DelayThread latency
  (2c9c5f5): only MCMAN.IRX and MCSERV.IRX use it.

Credit: upstream PS2Recomp (ran-j and contributors) for 0008; dbziw-recomp and Voicedrew11/holyland
for pointing at the V4-5 bug. Written fresh for our code; no code copied beyond upstream PS2Recomp's own patch.
