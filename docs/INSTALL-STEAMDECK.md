# Installing on a Steam Deck

The game is built on your Deck from your own disc. Nothing from the game is in this package.

## What you need

- A Steam Deck with an up-to-date SteamOS (tested on SteamOS 3.9.5, which has distrobox and podman built in; nothing to install on SteamOS).
- Your own copy of Dragon Ball Z: Budokai 3, USA Greatest Hits (SLUS-20998), as an .iso made from your disc.
  Other versions (PAL, Japanese, mods) are refused by the installer.
- About 15 GB free on the internal drive (the build needs about 10 GB, the Ubuntu container about 1.5 GB, plus your ISO).
- An internet connection (the installer downloads Ubuntu's build tools, PS2Recomp and PCSX2's renderer).
- The Deck plugged in: the build takes 60-90 minutes.

## Steps

1. Switch to Desktop Mode (Steam button > Power > Switch to Desktop).
2. Open Konsole (application menu > System > Konsole).
3. Create the Ubuntu container (one time; a small download):

   ```
   distrobox create -n b3 -i ubuntu:24.04
   ```

   If it asks whether to download the image, answer Y.
4. Enter it:

   ```
   distrobox enter b3
   ```

   The first time takes a few minutes while it sets itself up. Your prompt then ends in `@b3`.
   The container shares your home folder, so the same files are visible inside and outside it.
5. Download the package from the GitHub **Releases** page (**Source code (tar.gz)**) and put it in your home folder.
   In Dolphin: right-click it > Extract > Extract archive here. This makes a folder named after the release, for example
   `Budokai-3-Recomp-alpha-1`. Rename that folder to `budokai3-recomp` (right-click > Rename), so the paths below match.
6. Copy your Budokai 3 ISO into `~/budokai3-recomp` (or note where it is).
7. In Konsole, inside the container:

   ```
   cd ~/budokai3-recomp
   ./install.sh
   ```

   or `./install.sh /path/to/your.iso` if the ISO is somewhere else.
   - It checks the Deck, extracts the ISO into `game/disc` (your ISO is only read), then builds the game.
   - sudo does not ask for a password inside the container.
   - At the end it asks two picture questions (shape: 4:3 / 16:10 / 16:9 / auto; resolution: 1x / 2x / 3x) and whether to add
     a menu entry. Answer y to the menu entry if you want the game in Steam.
   - If it stops (no internet, full disk), fix that and run `./install.sh` again: finished parts are skipped.
8. Leave the container: `exit`.

## Add it to Steam

In Desktop Mode, either:
- open the application menu, find **Budokai 3 (recomp)** (under Games), right-click it > **Add to Steam**, or
- open Steam > Games > **Add a Non-Steam Game to My Library** > tick **Budokai 3 (recomp)** > Add Selected Programs.

Back in Game Mode it is in your Library under **Non-Steam**.
Without Steam: run `~/budokai3-recomp/game/run.sh` in Konsole (outside the container).

The first launch may stutter briefly in the opening and the first fight while graphics are prepared; later starts are smooth.

## Settings

- Picture shape and resolution: run `./install.sh --settings` in the package folder (no rebuild; works inside or outside
  the container), or set a Steam launch option (game > Properties > Launch Options), for example
  `PS2X_WIDESCREEN=16:9 %command%` or `PS2X_GS_UPSCALE=2 %command%`. A launch option wins over the settings file.
- Controls: Deck controller (A = Cross, B = Circle, X = Square, Y = Triangle, menu button = Start, view button = Select);
  keyboard: Enter = Start, X = Cross, C = Circle, Z = Square, V = Triangle, arrow keys.
- Saves are in `game/disc/mc0` and `mc1`. Copy them somewhere safe now and then.

## Updating

Your game, saves and settings live inside `~/budokai3-recomp`, so an update goes into that same folder.

1. Back up your saves first. In Konsole:

   ```
   B=~/budokai3-saves-$(date +%Y-%m-%d); mkdir -p "$B" && cp -a ~/budokai3-recomp/game/disc/mc0 ~/budokai3-recomp/game/disc/mc1 "$B"/
   ```

   (or copy the folders `game/disc/mc0` and `mc1` somewhere safe in Dolphin).
2. Download the new release (**Source code (tar.gz)**) and extract it in your home folder as before. It makes a new folder,
   for example `Budokai-3-Recomp-alpha-2`. Do not rename this one.
3. Copy everything inside the new folder into your existing `~/budokai3-recomp`, replacing the old files
   (Dolphin: open the new folder, select all, copy, paste into `~/budokai3-recomp`, choose **Overwrite All**). Your `game`
   folder is not in the download, so your saves and settings are not touched. Then delete the new folder.
4. In Konsole:

   ```
   distrobox enter b3
   cd ~/budokai3-recomp
   ./install.sh
   ```

   The installer backs up your saves again (to `backups/`) and keeps your picture settings. This rebuilds the whole game: about an
   hour on a Steam Deck, like the first install. Keep it plugged in.

## Reporting a bug

Start the game once with extra diagnostics, do what caused the problem, then attach `game/budokai3-log.txt`:
- from Konsole: `B3_DEBUG=1 ~/budokai3-recomp/game/run.sh`
- or from Steam: set the launch option `B3_DEBUG=1 %command%` (remove it again afterwards).

## Uninstalling

1. Copy `game/disc/mc0` and `mc1` somewhere if you want to keep your saves.
2. Remove the game from Steam (Library > the game > Manage > Remove non-Steam game from your library).
3. Delete the `~/budokai3-recomp` folder and the menu entry `~/.local/share/applications/budokai3-recomp.desktop`.
4. Remove the container: `distrobox rm b3`.
