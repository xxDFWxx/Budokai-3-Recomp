# Budokai-3-Recomp

An unofficial native port of **Dragon Ball Z: Budokai 3** (PlayStation 2) for **Linux and the Steam Deck**, built with [PS2Recomp](https://github.com/ran-j/PS2Recomp) static recompilation.

> **Alpha.** It plays well on the Steam Deck, but expect rough edges. See [KNOWN-ISSUES.md](KNOWN-ISSUES.md) before reporting a bug.

**This repository contains no game code, assets or data. You need your own legally obtained copy of the game.**

## What it is

Instead of emulating the PS2 while you play, the game's code is translated into C++ and compiled into a native Linux program, on your own machine, from your own disc. Graphics are drawn by PCSX2's renderer, built into the port.

What you get today:

- 60 fps in fights on the Steam Deck, including heavy stages, transformations and beam clashes.
- Tested so far: Dragon Universe (story mode), Duel, World Tournament and Practice.
- The game's movies with sound, including the opening and ending.
- Steam Deck controls, including both sticks, and launching from Game Mode.
- Optional resolution scaling and widescreen (both off by default, so the game looks as it did on a PS2 unless you choose otherwise).

## Supported versions

| Version | Status |
|---|---|
| USA Greatest Hits (SLUS-20998) | **Supported** |
| USA original release (SLUS-20998) | Not yet: a separate port, planned |
| Europe (SLES-53346) | Not yet: planned |

The setup script checks your copy and tells you if it isn't a supported version.

## Requirements

- Linux on an x86-64 CPU with AVX2 (any Steam Deck, and most PCs from the last ten years).
- Your own copy of the USA Greatest Hits release, as a disc image.
- Time for the first build: the game is compiled on your machine, which takes about an hour on a Steam Deck. Later updates to our code are quicker.

## Installation

You point the guided setup script at your disc image. It:

1. checks the file and identifies the version;
2. checks your CPU, disk space and memory before starting;
3. generates the game code from your disc and compiles it (this is the long step);
4. adds a shortcut so the game appears in Steam's Game Mode.

Step-by-step commands will be added here with the setup script in the first release.

## Options

All options are off by default.

| Option | Choices | Notes |
|---|---|---|
| Widescreen | 4:3 (default), 16:10 (Steam Deck), 16:9 (PC/TV), auto | Widens the 3D view. The HUD is stretched in widescreen. |
| Resolution scaling | 1× (default), 2×, 3× | 2× holds 60 on the Deck. 3× can dip slightly in the heaviest stages. |

## Legal

- This is an unofficial fan project. It is **not affiliated with, endorsed by or sponsored by** Bandai Namco, Dimps, Toei Animation, Bird Studio or Shueisha. Dragon Ball Z and Budokai are trademarks of their respective owners.
- **No game code, assets or data are distributed.** The game code is generated from your own disc on your own machine and is never shipped. The function map and configuration in this repository contain only addresses and names. The native VU1 renderer is our own reimplementation, written for performance.
- Please don't ask for, share or link to game files, disc images or pre-built game programs in issues or discussions. They will be deleted.
- **Free, always.** This project will never be sold, paywalled or tied to donations.

### Takedown policy

If a rights holder asks us to remove anything, we will comply straight away: we remove the parts named (or the whole project), then rewrite or withdraw them. We will not counter-notice or re-upload. Contact us through a GitHub issue or the repository owner's GitHub profile.

## Licence

GPL-3.0. See [LICENSE](LICENSE). PS2Recomp and PCSX2 are both GPL-3.0 licensed, and this project builds on them.

## Credits

- **xxDFWxx**: project lead, testing.
- **[PS2Recomp](https://github.com/ran-j/PS2Recomp)** by ran-j and contributors: the recompiler and runtime this port is built on.
- **[PCSX2](https://github.com/PCSX2/pcsx2)** team: the GS renderer used for graphics.
- The PCSX2 community's widescreen patch for SLUS-20998, on which our widescreen values are based.
- Other PS2Recomp projects, especially Gitaroo Man Native, for showing what native PS2 ports can do.

### Built with AI

This port was built with a lot of help from AI. Much of the code, the debugging and the testing tools were written by Claude (Anthropic), working under xxDFWxx's direction, with xxDFWxx testing every build on real hardware. We'd rather say so up front.
