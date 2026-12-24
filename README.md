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

- **Steam Deck** (the only platform tested so far), or a Linux PC with an x86-64 CPU that supports AVX2 (most PCs from the last ten years). On a PC the installer expects Ubuntu 24.04, either installed or in a container.
- Your own copy of the USA Greatest Hits release (SLUS-20998), as a disc image made from your disc.
- About 15 GB of free space and an internet connection: the installer downloads the build tools, PS2Recomp and PCSX2's renderer.
- Time for the first build: the game is compiled on your machine, which takes **60–90 minutes on a Steam Deck** (about 75 in our tests). Keep the Deck plugged in.

## Installation

Download the latest release from this repository's **Releases** page (**Source code (tar.gz)**) and extract it in your home folder. It makes a folder named after the release, such as `Budokai-3-Recomp-alpha-1`: **rename it to `budokai3-recomp`** (once), and put your disc image inside it.

**Steam Deck:** follow [docs/INSTALL-STEAMDECK.md](docs/INSTALL-STEAMDECK.md). In short, in Desktop Mode, in Konsole:

```
distrobox create -n b3 -i ubuntu:24.04
distrobox enter b3
cd ~/budokai3-recomp
./install.sh
```

The installer:

1. checks your machine (CPU, disk space, memory) before starting;
2. checks your disc image and refuses anything other than the USA Greatest Hits release;
3. extracts it (your disc image is only read, never changed);
4. generates the game code from your disc and compiles it (the long step);
5. asks two picture questions (shape and resolution) and offers a menu entry you can add to Steam.

If it stops (no internet, full disk), fix the problem and run `./install.sh` again: finished steps are skipped.

**Updating:** back up your saves (`game/disc/mc0` and `mc1`), extract the new release, copy everything inside it into your existing `~/budokai3-recomp` folder (overwrite all), then run `./install.sh` again. Your saves and settings live in the `game` folder, which a release never contains. The full steps are in the [install guide](docs/INSTALL-STEAMDECK.md#updating).

The first launch may stutter briefly in the opening movie and the first fight while graphics are prepared. Later starts are smooth.

## Options

Defaults match the original game (4:3, 1×).

| Option | Choices | Notes |
|---|---|---|
| Widescreen | 4:3 (default), 16:10 (fills the Steam Deck screen), 16:9 (PC/TV), auto | Widens the 3D view. Movies keep their original 4:3 shape with side bars. The HUD is stretched in widescreen. |
| Resolution scaling | 1× (default), 2×, 3× | 2× holds 60 on the Deck. 3× can dip slightly in the heaviest stages. |

To change them: run `./install.sh --settings` in the package folder (no rebuild), or set a Steam launch option (the game's Properties → Launch Options), for example `PS2X_WIDESCREEN=16:10 %command%` or `PS2X_GS_UPSCALE=2 %command%`. A launch option wins over the settings file.

An in-game settings menu is planned for the beta.

## Reporting bugs

Check [KNOWN-ISSUES.md](KNOWN-ISSUES.md) first. Then start the game once with extra diagnostics (`B3_DEBUG=1 ./run.sh` in the game folder, or the Steam launch option `B3_DEBUG=1 %command%`), repeat what went wrong, and open an issue with:

- what you were doing;
- your hardware (Steam Deck, or your PC's CPU and GPU);
- the log file, `game/budokai3-log.txt`.

**If the game crashes, the log is especially useful:** it records what the renderer was doing at the moment of the crash.

## Staying safe

- **The only official source is [github.com/xxDFWxx/Budokai-3-Recomp](https://github.com/xxDFWxx/Budokai-3-Recomp).** Don't download this project from anywhere else: re-uploads on other sites, Discord, file hosts or video descriptions may contain malware.
- **This project never asks you to download a game.** You make the disc image from your own disc. Sites offering game downloads are a common source of malware.
- **There is no Windows version yet.** Any `.exe` claiming to be this port is fake.
- **The installer never asks for your Steam, GitHub or other account details**, and inside the container it doesn't need a password.
- Future releases will come with checksums so you can confirm your download is genuine.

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
