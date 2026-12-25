# Proposed runtime fixes (not yet in the build)

Found on 2026-12-25 by comparing our runtime with upstream PS2Recomp (commits after our base a25c97a) and with
the runtime patch series vendored by TheSlackbringer/dbziw-recomp (GPL-3.0). Each patch applies on top of
`../all-runtime-changes.diff`, on PS2Recomp a25c97a. Both compile (syntax check only). Neither has been built
into the game or run yet: the Deck tests them first, and they join `all-runtime-changes.diff` only if the
checks pass.

## 0008-lq-sq-force-16-byte-alignment.diff
- Port of upstream PS2Recomp a4dabd4 (#400). The EE ignores the low 4 bits of the address on LQ and SQ
  (128-bit loads and stores). Our runtime read and wrote the exact unaligned bytes on the fast path, and the
  slow path threw an exception.
- Why it may matter for Budokai: `dmaRefImage` (0x104BE8) sets the shift amount from an address
  (MTSAB), loads with LQ and realigns with QFSRV, the pattern that relies on this. If it ever runs with an
  unaligned source, the image data it packages is shifted.
- Includes upstream's unit tests (ps2xTest/src/ps2_memory_tests.cpp).

## 0009-vif1-unpack-v4-5-bit-positions.diff
- VIF1 UNPACK V4-5 (16-bit 5:5:5:1 colours) stored the raw 0-31 fields instead of expanding them
  (R, G, B << 3; A << 7), so such colours came out 8x too dark. The same fix is in dbziw-recomp's patch
  0007 (from Voicedrew11/holyland) and matches PCSX2. Only matters if Budokai's data uses V4-5.

## Checked and not needed
- VU1 EFU opcode numbers (ERSQRT/ESIN/EATAN/EEXP): already right in our base.
- CVT.W.S truncation: we already fixed it ourselves (2026-12-16, in all-runtime-changes.diff).
- VU1 RSQRT with a zero radicand and the EATAN constant: the game's VU1 microcode in the executable has
  no RSQRT or EFU instructions (scan of 240 MPG chunks: only DIV, 410 times). Microcode loaded from
  data files was not scanned.
- IOP ReleaseWaitThread fix (upstream d21b8ac): no game module imports it. DelayThread latency
  (2c9c5f5): only MCMAN.IRX and MCSERV.IRX use it.

Credit: upstream PS2Recomp (ran-j and contributors) for 0008; dbziw-recomp and Voicedrew11/holyland
for pointing at the V4-5 bug. Written fresh for our code; no code copied beyond upstream PS2Recomp's own patch.
