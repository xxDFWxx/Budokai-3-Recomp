# Budokai-3-Recomp

An unofficial native port of **Dragon Ball Z: Budokai 3** (PlayStation 2) for **Linux and the Steam Deck**, built with [PS2Recomp](https://github.com/ran-j/PS2Recomp) static recompilation.

> **Beta 1.1.** It plays well on the Steam Deck, and it now installs with a launcher: no terminal, no container. Expect some rough edges, and see [KNOWN-ISSUES.md](KNOWN-ISSUES.md) before reporting a bug. **Testers wanted**, especially on Steam Deck OLED and other Linux PCs.

**This repository contains no game code, assets or data. You need your own legally obtained copy of the game.**

## What it is

Instead of emulating the PS2 while you play, the game's code is translated into C++ and compiled into a native Linux program, on your own machine, from your own disc. Graphics are drawn by PCSX2's renderer, built into the port.

What you get today:

- 60 fps in fights on the Steam Deck, including heavy stages, transformations and beam clashes.
- Tested so far: Dragon Universe (story mode), Duel, World Tournament and Practice.
- The game's movies with sound, including the opening and ending.
- Steam Deck controls, including both sticks, and launching from Game Mode.
- Optional resolution scaling and widescreen, filling the whole screen in Game Mode.
- A launcher that sets everything up, adds the game to Steam, backs up your saves and offers updates (never downloading anything unless you say so).

## Supported versions

| Version | Status |
|---|---|
| USA Greatest Hits (SLUS-20998) | **Supported** |
| USA original release (SLUS-20998) | Not yet: a separate port, planned |
| Europe (SLES-53346) | Not yet: planned |

The launcher checks your copy and tells you clearly if it isn't a supported version.

## Requirements

- **Steam Deck** with up-to-date SteamOS (the platform we test on), or a Linux PC with an x86-64 CPU that supports AVX2 (most PCs from the last ten years). Other Linux PCs should work; please report how it goes.
- Your own copy of the USA Greatest Hits release (SLUS-20998), as a disc image (`.iso`) made from your disc.
- About 12 GB of free space and an internet connection during setup: it downloads PS2Recomp and PCSX2's renderer at fixed versions. Setup also downloads the compiler and build tools (about 145 MB), at fixed versions and checked.
- Time for the first build: the game is compiled on your machine, which takes **60–90 minutes on a Steam Deck**. Keep the Deck plugged in; the launcher keeps it awake while it builds.

## Installation

**Steam Deck:** the full steps are in [docs/INSTALL-STEAMDECK.md](docs/INSTALL-STEAMDECK.md). In short, in Desktop Mode:

1. From this repository's **Releases** page, download **`budokai3-recomp-beta-1.1.tar.xz`** (not "Source code").
2. Extract it somewhere permanent, such as your home folder. You get a folder called `budokai3-recomp`.
3. Put your disc image in Downloads or on the SD card.
4. Double-click **`budokai3-launcher`** in that folder and follow the screens: it finds your disc image, checks it, asks two picture questions, builds the game, and adds it to Steam.

Your disc image is only read, never changed. If setup is interrupted (power, sleep), start the launcher again and choose **Resume**: finished parts are kept.

**Coming from the alpha?** Install Beta 1.1 as above. When it finishes, the launcher finds your alpha saves and offers to copy them across (the old folder isn't changed). Once you have checked your saves are there in the new version, you can delete the old alpha folder and its distrobox. It also offers to make your old Steam shortcut start this version, so you don't get two.

**Every start after that** goes straight into the game. **Hold Select (or B) while it starts** to open the launcher's start screen: settings, updates, save backups, and help and logs.

**Updating:** when a new version is out, the launcher tells you when you start the game, with what's new and the download size, and asks first. It backs up your saves, checks the download against its checksum, and rebuilds (a few minutes, or 60–90 minutes if the game code changed). It never downloads anything unless you choose **Update now**.

The first launch may stutter briefly in the opening movie and the first fight while graphics are prepared. Later starts are smooth.

## Options

Defaults match the original game (4:3, 1×).

| Option | Choices | Notes |
|---|---|---|
| Widescreen | 4:3 (default), 16:10 (fills the Steam Deck screen), 16:9 (PC/TV), auto | Widens the 3D view. Movies keep their original 4:3 shape with side bars. The HUD is stretched in widescreen. |
| Resolution scaling | 1× (default), 2×, 3× | 2× holds 60 on the Deck. 3× can dip slightly in the heaviest stages. |

To change them: hold Select while the game starts and choose **Settings** (no rebuild), or set a Steam launch option (the game's Properties → Launch Options), for example `PS2X_WIDESCREEN=16:10 %command%` or `PS2X_GS_UPSCALE=2 %command%`. A launch option wins over the settings.

An in-game settings panel is planned for Beta 2.

## Reporting bugs

Check [KNOWN-ISSUES.md](KNOWN-ISSUES.md) first. Then:

1. Hold Select while starting, and turn on **Settings → Bug report mode**.
2. Play until the problem happens again, then quit.
3. Hold Select while starting again, and choose **Help and logs → Copy the logs to the Desktop**.
4. Open a **New issue** here and fill in the bug report form, attaching the logs.

**If the game crashes, the log is especially useful:** it records what the renderer was doing at the moment of the crash.

## Staying safe

- **The only official source is [github.com/xxDFWxx/Budokai-3-Recomp](https://github.com/xxDFWxx/Budokai-3-Recomp).** Don't download this project from anywhere else: re-uploads on other sites, Discord, file hosts or video descriptions may contain malware.
- **This project never asks you to download a game.** You make the disc image from your own disc. Sites offering game downloads are a common source of malware.
- **There is no Windows version yet.** Any `.exe` claiming to be this port is fake.
- **The launcher never asks for your Steam, GitHub or other account details, or a password.**
- Each release comes with a `.sha256` checksum file next to the download. The launcher checks updates against it automatically; to check a download by hand, run `sha256sum -c budokai3-recomp-beta-1.1.tar.xz.sha256` in the folder you downloaded it to.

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
- novapowers' [DBZ Budokai 3 HD Collection recomp](https://github.com/novapowers0/DBZ-Budokai-3-HD-Collection) (Xbox 360 version), whose features inspired parts of our roadmap. We write our own code; none of theirs is used.

### Built with AI

This port was built with a lot of help from AI. Much of the code, the debugging and the testing tools were written by Claude (Anthropic), working under xxDFWxx's direction, with xxDFWxx testing every build on real hardware. We'd rather say so up front.
