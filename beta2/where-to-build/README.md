# Beta 2: "where to build" (chat, 29 Dec)

Settings > **Build files** lets the player put the build files (about 8 GB) on another drive. **The game itself, its disc files and the saves always stay on internal storage**, because reading the game from an SD card stalls it (round 47).

## What's done (in launcher/ and install-engine.sh on beta2-prep)

- `launcher/src/core/storage.*`: lists internal storage plus every drive mounted directly in /run/media/<user> or /run/media, with free space, the kind of drive (SD card from mmcblk, external from sd*), and whether it's usable:
  - exFAT, FAT and NTFS can't hold build files (no Linux permissions or links). They're shown greyed out with "Fine for backups".
  - Other unsupported formats, read-only drives and drives with less than about 8.3 GB free are greyed out too, each with its reason.
- `launcher.ini` key `build_location` (absent = default). The build folder there is `<drive>/budokai3-recomp-build`; the launcher hands it to install-engine.sh as B3_WORK, as before.
- **Missing drive guard:** if the chosen drive isn't connected (or became unusable), the launcher won't start a build or update. It says to plug it in or choose another place, so an absent drive is never "created" as an empty folder under /run/media.
- Space check per drive: when the build files are on another drive, they need about 8.3 GB there and the game about 2.9 GB on internal storage (same total as before, 12 GB). Same drive: unchanged.
- `install-engine.sh`: the same per-drive check, and it refuses exFAT, FAT and NTFS for the build folder with a clear message. Run here for the same-drive, split-drive and exFAT cases (the exFAT case faked).
- Changing the location: a dialog explains the next update or rebuild builds there from scratch (60–90 minutes) and offers to delete the old build files or keep them.
- Uninstall also removes a moved build folder, by its exact name only. Tested: a file beside it on the same drive is kept.
- First run: the "This machine isn't ready yet" screen (for example, not enough space) offers "Choose where the build files go".
- Tests: 185 of 185 launcher tests pass (35 new). The app builds; screenshots here.

## Still for the Deck

1. Build the launcher on the Deck and look at the page with the real SD card (it should say "SD card (SD_1.5_TB)") and with the 2 TB drive plugged in (exFAT: greyed out, "Fine for backups").
2. One real build with the build files on the SD card, on a test install. Check the game still starts from internal storage, and time the build against internal (expected: somewhat slower).
3. Unplug the drive the build files are on, then start the launcher: it must refuse to update or rebuild, with the message.
