# Installing on a Steam Deck (Beta 2)

The game is built on your Deck from your own disc. Nothing from the game is in the download, and the launcher never downloads the game.

New in Beta 2: a quick menu in the game, more picture and sound settings, vibration, and the choice of where the build files go.

## What you need

- A Steam Deck with an up-to-date SteamOS. No container, no terminal and no password are needed.
- Your own copy of Dragon Ball Z: Budokai 3, **USA Greatest Hits** (SLUS-20998), as an `.iso` made from your disc.
  The launcher checks it and tells you clearly if it's another version (PAL, Japanese, the original USA print, or a mod).
- About **12 GB** free (the build, the extracted disc files and the game), plus your ISO.
- An internet connection during setup (it downloads the build tools, PS2Recomp and PCSX2's graphics renderer, all at fixed versions).
- The Deck **plugged in**: setup takes about **60–90 minutes**. The launcher keeps the Deck awake while it builds.

## Install

1. Switch to **Desktop Mode** (Steam button > Power > Switch to Desktop).
2. Download **budokai3-recomp-beta-2.tar.xz** from the [Releases page](https://github.com/xxDFWxx/Budokai-3-Recomp/releases).
   Use the file with that name, not "Source code".
3. In Dolphin, right-click it > **Extract > Extract archive here**. You get a folder called `budokai3-recomp`.
   Keep it somewhere permanent, for example your home folder or `~/Games`.
4. Put your Budokai 3 ISO in **Downloads** (or anywhere on the SD card).
5. Open the `budokai3-recomp` folder and double-click **budokai3-launcher**.
6. Follow the screens:
   - **Find your disc image:** your ISO should be listed. If not, choose **Browse** and go to it.
   - **Picture shape** and **Resolution:** you can change both later.
   - **Choose where the build files go** (optional): they take about 8 GB and can go on the SD card or another Linux-formatted drive (not exFAT or NTFS).
     The game and your saves always stay on internal storage. You can change it later in Settings > Build files.
   - **Start building:** leave it running. If it's interrupted (power, sleep), start the launcher again and choose **Resume**.
   - **Add to Steam:** one button. Then it's in your Library under **Non-Steam** in Game Mode. If the alpha's shortcut is already there,
     the launcher offers to make it start this version instead, so you don't get two (Steam closes and opens again to do this).
   - Playing the alpha already? The launcher finds your old saves and offers to copy them across (the old folder isn't changed).
7. Back in **Game Mode**, start **Budokai 3 (Recomp)** from your Library.

The first launch may stutter briefly in the opening and the first fight while graphics are prepared; later starts are smooth.

## Every start after that

Starting it goes **straight into the game**. **Hold Select (or B) while it starts** to open the start screen instead:

- **Settings:** picture shape, resolution, picture effects, volume, sound timing, vibration, where the build files go, "Always show this screen", update checks, Bug report mode, rebuild, uninstall.
- **Updates:** see below.
- **Saves:** back up now, restore a backup, import saves from an older install.
- **Help and logs:** copy your logs to the Desktop for a bug report.

A Steam launch option still wins over the settings (game > Properties > Launch Options), for example `PS2X_WIDESCREEN=16:9 %command%`.

## Quick menu (while you play)

**Hold Select** (the view button) for half a second, or press **Select + Start**. The game pauses. Up and Down move, Left and Right change a setting,
B goes back to the game. Your changes are saved. Sound timing, picture shape and resolution change the next time you start.

- **Restore defaults** (press A twice) puts every setting in the menu back, including picture shape (4:3) and resolution (1x).
- **Quit the game** (press A twice) goes back to Steam. Anything since your last save is lost.
- A quick tap of Select still opens the game's own Help.

## Updates

When a new version is out, the launcher tells you when you start the game: what's new, the download size, and **Update now** or **Not now**. It never downloads anything unless you choose Update now. It then backs up your saves, checks the download, and rebuilds (a few minutes, or 60–90 minutes if the game code changed). Going from Beta 1.1 to Beta 2 is a full rebuild, so keep the Deck plugged in.

To stop it checking: Settings > Check for updates > Off.

## Where your things are

- Your game, saves, settings, logs and the build files: `~/.local/share/budokai3-recomp/` (a hidden folder; in Dolphin press Ctrl+H to show it).
  If you chose another drive for the build files, they are in a `budokai3-recomp-build` folder on that drive.
- Saves: `game/disc/mc0` and `mc1` in there. Backups (made before every install, update and restore): `save-backups/`.
- The program: the `budokai3-recomp` folder you extracted. Updates replace its files; they never touch your saves.

## Controls

Deck controller: A = Cross, B = Circle, X = Square, Y = Triangle, menu button = Start, view button = Select.
Keyboard: Enter = Start, X = Cross, C = Circle, Z = Square, V = Triangle, arrow keys.

**Back buttons (optional):** the game doesn't use the Deck's four back buttons by itself, but you can give them any button in Steam: in Game Mode, press the Steam button > Controller settings > Edit layout > Back grip buttons. A suggested start:
- **L4 = Select** (the view button), so you can reach it without moving your thumb.
- **R4 = Start** (pause).
- **L5 and R5 = the two face buttons you press most**, so you can use them without letting go of the stick.

This only changes your Steam layout for this game, and **Reset to default** undoes it.

## Uninstall

Hold Select while starting > Settings > **Uninstall**. You choose whether to keep your saves (kept by default).
Then delete the `budokai3-recomp` folder, and remove the shortcut in Steam (Manage > Remove non-Steam game). Your ISO is never touched.

## Something wrong?

See [KNOWN-ISSUES.md](../KNOWN-ISSUES.md) first. Then: Settings > **Bug report mode** On, play until it goes wrong, then Help and logs > **Copy the logs to the Desktop**, and open an issue on GitHub with them attached. Never attach game files.

## Only download from here

The only official source is **github.com/xxDFWxx/Budokai-3-Recomp**. There is no Windows version yet, so any `.exe` claiming to be this is fake. The launcher never asks for account details or passwords.
