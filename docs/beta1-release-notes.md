# Beta 1 release notes (draft for xxDFWxx's approval)

Paste the part between the lines into the release description (RELEASING.md step 4). The announcement is below it.
Every figure comes from the Deck's checks on 26–27 December 2026 (16:10, 2x resolution, Steam Deck). Check them against
the Deck's final report before publishing, and update anything that changed.

---

The first beta. It comes with a launcher: no terminal and no container. You still build the game on your own machine from your own disc image (USA Greatest Hits, SLUS-20998). Nothing from the game is in the download.

### What's new

- **A launcher does the whole setup.** It finds and checks your disc image, builds the game (about 60–90 minutes on a Steam Deck, with an honest time estimate), keeps the Deck awake while it works, and resumes if it's interrupted. It runs on plain SteamOS: no distrobox needed.
- **Add to Steam in one button.** If you played an alpha, the launcher offers to make your existing shortcut start Beta 1, so you don't end up with two. It also finds your alpha saves and offers to copy them across. Your alpha folder isn't changed.
- **Start screen.** Hold **Select** while the game starts (during the splash) for its settings: picture shape (widescreen), resolution and Bug report mode.
- **Fixed: garbage graphics and a crash after Dragon Universe.** At the start of fights, the game asks the graphics chip to copy the picture back into memory. The alphas sent that copy the wrong way, so leftover data could be drawn as junk and, at worst, crash the game, usually after playing Dragon Universe and then a Duel. alpha-2 has this bug too.
- **Fixed: giant see-through triangles in fights.** Skid dust was being drawn at the wrong angle and could cover part of the screen for a second or two. alpha-2 has the same mistake.
- **Fixed: side bars staying on after skipping the opening.** In widescreen, skipping the opening movie early could leave 4:3 side bars on the menus and into fights for up to 3 minutes. The bars now end when the opening ends or is skipped, and the stage select stays widescreen.

### Speed

60 fps in fights, measured on a Steam Deck at 16:10 and 2x. The slowest 5 seconds of a fight on each test stage: Plain 60.0, Hyperbolic Time Chamber 59.6, Mountains 59.4, World Tournament 59.0, Archipelago 57.8.

### Installing

Download **budokai3-recomp-beta-1.tar.xz** below and follow the [install guide](https://github.com/xxDFWxx/Budokai-3-Recomp/blob/beta-1/docs/INSTALL-STEAMDECK.md). You need about 12 GB free, and the Deck plugged in.

**Coming from alpha-1 or alpha-2:** install Beta 1 as new, following the guide. The launcher offers to copy your saves across and to switch your Steam shortcut. Keep your alpha folder until you're happy with Beta 1.

### Known issues

The main ones (full list in [KNOWN-ISSUES.md](https://github.com/xxDFWxx/Budokai-3-Recomp/blob/beta-1/KNOWN-ISSUES.md)):

- A short slowdown at the start of most fights, and the odd small dip mid-fight, sometimes with slightly distorted music. These are a few frames at most; the rest of the fight holds 60.
- A brief hitch at the last camera cut of the Archipelago intro.
- If you've moved the game's files to an SD card, a big copy or download to that card can stall the opening movie. Let the copy finish first. A normal install keeps the game on internal storage.
- In widescreen, if a movie stalls for more than about 1.5 seconds, its side bars can disappear until it carries on.

Found a bug? Turn on **Bug report mode** (hold Select while starting > Settings), play until it happens, and attach the log to an [issue](https://github.com/xxDFWxx/Budokai-3-Recomp/issues/new/choose).

This is an unofficial fan project, not affiliated with Bandai Namco, Dimps or the Dragon Ball rights holders. Built with PS2Recomp and PCSX2's renderer, with a lot of help from AI (see README).

---

## Announcement (short post)

Budokai 3 Recomp Beta 1 is out. It's a native Linux and Steam Deck build of Dragon Ball Z: Budokai 3, recompiled from the PS2 game. This beta adds a launcher: pick your own disc image (USA Greatest Hits), press build, and add it to Steam in one button. No terminal needed. It also fixes the garbage graphics and the crash some of you saw after Dragon Universe. 60 fps in fights on the Deck. Bring your own disc: no game files are included or downloaded. Release and install guide: https://github.com/xxDFWxx/Budokai-3-Recomp/releases
