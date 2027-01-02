# Beta 3: music that keeps its pitch (A2)

> **Folded in (2 Jan):** this folder's runtime patches are now part of `patches/all-runtime-changes.diff` on beta3-prep, and `texturepacks/0001` is applied to `gs_pcsx2/`. The files here are kept for review; don't apply them again.

After a slow moment (a frame dip, a load) the sound catches up by playing up to 5% faster for a while. Until now
that speed change also raised the pitch (about 5%, close to a semitone at full catch-up). With the new option,
catching up goes through SoundTouch's time-stretch instead, as PCSX2's "TimeStretch" audio sync does, so the
music stays in key.

- Setting: `keep_pitch = on` in settings.txt (launch option `PS2X_KEEP_PITCH=on`), or launcher > Settings >
  Graphics and sound > "Music while catching up". **Off by default for now**: the plan is to make it the default once
  it has been heard on the Deck (see below).
- Runtime patch `0001-runtime-keep-pitch.diff` (after `fixes/0001`): `Spu2FrameRing::setKeepPitch()`; the same
  two-stage catch-up curve decides the speed, and it counts what SoundTouch is holding, so the total sound delay stays
  at the chosen target (200 ms with Steady). SoundTouch settings are PCSX2's defaults (30 ms sequence, 20 ms seek
  window, 10 ms overlap, no quick seek). The log says `[audio] keep pitch: on`.
- Build: SoundTouch (LGPL-2.1) is compiled from the copy inside PCSX2's source at our pinned commit
  (`3rdparty/soundtouch`), added to setup.sh's sparse checkout. Nothing new is downloaded from elsewhere. A build
  without it still works and says the option isn't available.

## Tested here (31 Dec)

- A 440 Hz test tone held at twice the target queue (full 5% catch-up): the old way plays it at 461.8 Hz; keep pitch
  plays it at 440.0 Hz while still taking 1.051 frames per frame played. At the target: 439.8 Hz, same loudness,
  normal speed, no gaps. Running dry pads silence and counts the gap.
- Runtime tests 557 of 559 (the 2 known movie-decoder failures). Builds with and without SoundTouch.
- Launcher tests 289 of 289; screenshot `screenshot-option.png`.

## Honest limits, to check on the Deck

- The tone test measures pitch, not sound quality. Time-stretch can smear sharp sounds (hits, drums) a little, and it
  processes all the time once on, even at normal speed. It needs listening: the opening movie, a fight with a dip,
  menus. If it sounds worse than the pitch change, it stays off by default.
- SoundTouch holds about 30-50 ms of sound itself. The total delay stays the same, so the ring keeps that much less in
  reserve, which could mean more gaps in dipping fights. The Deck run should count sound gaps with it on and off.
- CPU cost on the Deck: to measure (PCSX2 runs the same code at full speed on far weaker machines).

## Deck results (2 Jan, 16:10 at 2x; 2 runs each, on and off in turn; opening 3)

No measurable difference: same speed, about the same sound gaps (Tournament 1-2 per run
either way, HTC none, the opening one in 3 runs either way),
same CPU use (HTC and Tournament 178-187% of a core). How it sounds still needs a listener.
