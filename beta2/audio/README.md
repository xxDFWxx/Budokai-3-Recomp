# Beta 2 prep: the music slowing down during frame dips

Chat-side investigation, 27 Dec 2026. **Since 29 Dec both patches are in `patches/all-runtime-changes.diff`** (volume 100; the sound switch's default was `classic` at first and is `smooth200` since the listening test). The two .diff files stay for reference; don't apply them again.

## Measured on the Deck (29 Dec 2026)

Off-screen, mains power, 16:10, 2x. "Speed" is the music's lowest playback speed in a 5-second window (1.000 = normal). The [perf] line now ends in `speed lowest-highest`.

**The cause is confirmed.** Menus, movies and fights, by how fast the game ran in the window (60 = full speed):

| Game speed in the window | classic (1,000 windows) | smooth150 (128) | smooth200 (128) |
|---|---|---|---|
| 59.9 and up | median 0.991 | 1.000 | 1.000 |
| 59.5-59.9 | median 0.983, lowest 0.953 | 0.992, lowest 0.987 | 0.997, lowest 0.996 |
| 59.0-59.5 | median 0.968, lowest 0.952 | 0.980 (1 window) | 0.996 (2 windows) |
| below 59 | median 0.953 (12 windows) | 0.958 (4 windows) | 0.956 (3 windows) |

Small dips are all but hidden by smooth200 and much reduced by smooth150. A dip below 59 still reaches the 5% limit in every mode; few such windows were seen with the smooth modes.

**Opening movie with the game slipping often** (average 58.5-59.0, milder than the tester's session at 57; two runs of 95 s each). Correction: these runs had busy programs beside them *and* recorded their sound to the SD card the movie is read from, so part of the slips were storage pauses, not processor load. The comparison between the modes still holds:

| | classic | smooth150 | smooth200 |
|---|---|---|---|
| Sound gaps, both runs | 39 | 15 | 10 |
| Median lowest speed per window, run 1 / 2 | 0.967 / 0.954 | 0.969 / 0.967 | 0.972 / 0.968 |

So a larger queue removes most gaps, but **not** the lower pitch, when the game stays slow for a long time. That needs the slowdown itself fixed, or time-stretching.

**Where the sound breaks (ending movie, 29 Dec).** The sound the game itself makes (PS2X_AUDIO_CAPTURE) matched the original track in every run: no gap, no drift. All damage happens in the queue to the sound device when the game pauses. Disc reads run on the game thread, so a storage pause stops the game: with something writing to the same SD card, the movie slipped every 30 s (2-9 gaps in two classic runs, 0 in one smooth200 run); with nothing writing, it ran at 60.00 with 0 gaps. The log now says `[disc] slow read: N KB took M ms` when a read takes longer than a frame. In the tester's own ending the two real gaps (81 and 92 ms) match the log's 2 underruns; the rest is the music running about 1% slow while the queue refills. What paused the game there is not known yet.

`dropped` in the [perf] line now also counts sound lost because the queue was full (before, it was thrown away uncounted).

No sound was dropped in any fight run (by the old counter). Not done: listening (is the sound late on hits at 150 or 200 ms?), Game Mode, battery.

**In real play (the maintainer, Game Mode, mains, 29 Dec; one session per mode, not the same fights):**

| | classic | smooth150 | smooth200 |
|---|---|---|---|
| Opening: average / lowest 5 s | 59.83 / 59.2 | 59.90 / 59.3 | 59.98 / 59.8 |
| Opening: lowest music speed | 0.960 | 0.961 | 0.998 |
| After the opening: lowest 5 s | 58.0 | 57.4 | 58.4 |
| After the opening: sound gaps | 5 | 1 | 0 |
| After the opening: lowest music speed | 0.951 | 0.953 | 0.964 |

By ear: 150 and 200 hard to tell apart, hits not noticeably late. smooth200 is the Beta 2 default since 29 Dec ("Sound timing: Steady"); classic stays as "Low delay".

**Opening movie, mains, battery and disc reads (29 Dec).** Desktop Mode, classic, game on the SD card, 95 s of movie per run:

| | Runs | Average | Lowest 5 s | Gaps |
|---|---|---|---|---|
| Movie read from the card, mains | 3 | 59.44 / 59.63 / 59.64 | 58.4 / 58.6 / 59.0 | 2 / 0 / 0 |
| Movie read from the card, battery | 3 | 59.56 / 59.54 / 59.57 | 59.0 / 58.6 / 58.8 | 0 / 0 / 0 |
| Movie already in memory, battery | 2 | 59.95 / 59.91 | 59.4 / 59.0 | 0 / 0 |

Battery makes no difference here. Reading the movie from the card costs most of the lost time, mostly in reads shorter than the 16.7 ms that `[disc] slow read` reports. The processor stayed at 2.4 GHz in all eight runs. Not tested: battery in Game Mode, and the fight dips with cold and warm files.

**Movie read-ahead (29 Dec, in the runtime patch).** The game opens the movie file anew for every read and waits for it, so the system never reads ahead. A background thread now keeps the next 8 MB of the movie (`.SFD` only) in memory; `PS2X_DISC_AHEAD=0` turns it off. Hidden runs on mains, classic sound, 3 runs each; average speed and sound gaps:

| | Before, from storage | After, from storage | Already in memory (before / after) |
|---|---|---|---|
| Opening, internal storage | 56.70, gaps 95 / 91 / 98 | 59.87, gaps 0 / 0 / 0 | 59.88 / 59.84 |
| Opening, SD card | 59.40, gaps 1 / 1 / 2 | 59.80, gaps 0 / 0 / 0 | 59.87 / 59.81 |
| Fight start, internal storage | 59.66, gaps 4 / 4 / 9 | 59.75, gaps 3 / 3 / 3 | 59.88 / 59.91 |
| Fight start, SD card (5 runs before) | 59.84, gaps 2 / 0 / 0 / 3 / 2 | 59.76, gaps 4 / 4 / 2 | 59.83 / 59.83 |

- Internal storage was the slow one: each read of about 260 KB took up to 17 ms. That matches the tester's slow opening of 27 Dec (57.0, 78 gaps).
- First try, asking the system to load ahead (`posix_fadvise`) from the game thread for every file read in sequence: as good on internal storage (59.87, 0 gaps), but worse on the SD card (opening 3 / 3 / 4 gaps; fight start 59.41, 9 / 7 / 7 gaps). Dropped.
- Fights are not changed by this. Their start dips even with all files in memory, so that is not a storage problem; reading from internal storage adds a little to it.
- The log now totals the waiting: `[disc] 5 s: 20 reads, 5.0 MB, game waited 5 ms, longest 0.4 ms`.

**Volume:** recorded loudness at 100 / 40 / 0 = 4601 / 1844 / 0 (0.40 of full at 40). `volume = 40` in settings.txt gives the same (1845).

## What the tester hears (xxDFWxx)

Small dips at the start of fights and the odd one mid-fight, a few frames at most, noticed mostly as the music slowing or sounding slightly distorted.

## Likely cause (from reading the code and a simulation; to confirm on the Deck)

`Spu2FrameRing::pop()` in `ps2xRuntime/src/lib/ps2_audio_stream.cpp` (PS2Recomp, not changed by our runtime patches) keeps about 100 ms of sound queued. Whenever the queue is more than 10% away from that, it changes **playback speed by up to 5%** to catch up, by plain resampling. That changes the **pitch** too. A dip of a few frames empties the queue by that much, so the music plays slower and lower for several seconds. 5% is almost a semitone.

The 5% exists for a reason (the runtime's own comment): the game's emulated 48 kHz sound clock runs a few percent fast or slow against the Deck's, for example fast at the title screen. Any fix must still handle that drift.

## Simulation (sim/)

`sim/sim.cpp` drives the **real** ring code (extracted from the pinned PS2Recomp and linked in) and a parameterised copy, through frame dips and clock drift. The copy matches the real code exactly on all 9 scenarios. Assumptions: the game hands over 800 frames (one 60 fps frame) of sound per completed frame, and the Deck's audio callback takes 480 frames every 10 ms. The real callback size may differ; the Deck should confirm.

Worst playback-speed change (that is, pitch change) after settling. Full table in `sim/results-2026-12-27.txt`:

| Scenario | Now (100 ms) | smooth150 | smooth200 |
|---|---|---|---|
| 2 missed frames | 1.99% | 0.21% | 0.12% |
| 5 missed frames | 4.41% | 1.39% | 0.44% |
| 57 fps for 2 s | 3.75% | 2.05% | 0.65% |
| 57.8 fps for 5 s | 4.06% | 3.87% | 2.96% |
| 10 missed frames | 4.89% (one 108 ms gap) | 4.88% (one 158 ms gap) | 3.70%, no gap |
| Sound clock 3% fast | 3.46% | 3.57% | 3.31% |
| 3% slow + 5 missed | 4.79% (one gap) | 4.53% (one gap) | 4.89% (one gap) |

"smooth" = fill the queue fully before playing; within ±50% of the target, change speed by at most 0.5%; beyond that, ramp up to 5% as now. Settings that only used gentle catch-up couldn't keep up with a drifting clock: about 0.4 s of skips or gaps per 17 s (options A–E in the results file). That's why it's two-stage.

**Trade-off:** sound lags the picture by the queue length. That's 100 ms now, 150 or 200 ms with smooth. In a fighting game, 200 ms could feel late on hits. That's xxDFWxx's call by ear.

**What this doesn't fix:** steady clock drift still needs speed (pitch) changes, and long dips still cause some. The proper fix is **time-stretching**: changing speed without changing pitch, as PCSX2 does with the SoundTouch library (LGPL). The other fix is removing the dips themselves.

## The change (0001-audio-two-stage-catch-up.diff)

Applies cleanly to PS2Recomp at the pinned commit (a25c97a). It doesn't touch any file our other patches change.

- `PS2X_AUDIO_SYNC` = `classic` (the default in this diff; the game now defaults to `smooth200`), `smooth150` or `smooth200`. One line in the log says which.
- With the default, output is **sample-for-sample identical** to the original ring (checked by hashing 4 scenarios × 30 s of output from both).
- `smooth200` reproduces the simulation's numbers exactly (`sim/check_patched_ring.cpp`).
- New `spu2AudioTakeRateExtremes(&lowest, &highest)` for the perf log. In our runtime patch (perf block that prints "audio %.0f/s underruns +%llu dropped +%llu"), add the lowest and highest speed of the window, e.g. `speed 0.956–1.000`. That is the measurement that confirms or rules out this cause in real fights.
- Compiles (clang, syntax only, -Wall -Wextra) against the runtime's headers and raylib.

## Steps for the Deck

1. Apply the diff, add the speed range to the perf line, build.
2. **Confirm the cause:** Bug report mode on, fights on World Tournament and Archipelago with `classic`. Does the logged speed drop to around 0.95–0.97 exactly when the music sounds slow? If not, this isn't the cause, so stop and report.
3. If confirmed: the same fights with `smooth150` and `smooth200`. Log the speed range, underruns and dropped frames, and check the title screen too (clock drift).
4. xxDFWxx listens to `classic`, `smooth150` and `smooth200` in a couple of fights. Is the music steadier, and does the sound feel late on hits?
5. Longer term: time-stretching (SoundTouch, as PCSX2) and the dips themselves.

## Volume (0002-audio-volume.diff)

Applies on top of 0001. Reads `PS2X_VOLUME` (settings.txt `volume`, 0–100, default 100, same rules as the settings reader: plain digits, at most 3) and calls raylib's `SetAudioStreamVolume` once the stream exists. Logs `[audio] volume N%` when it isn't 100. Compiles; the parsing is checked on 10 cases (unset, empty, 0, 40, 100, 101, -5, 50%, 075, 0075). For live changes from the quick menu, call `SetAudioStreamVolume` again.
