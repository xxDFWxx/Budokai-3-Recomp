# Publishing a release (for xxDFWxx)

The release files are uploaded by hand (decided 2026-12-24): no token lives on the Deck. This takes about 5 minutes.

## Before you start (the Deck does this, with your OK)

- The Deck has pushed `main` and the tag (for example `beta-1`) to GitHub.
- The Deck has made **two files** and told you where they are and what the checksum is:
  - `budokai3-recomp-beta-1.tar.xz` (the download)
  - `budokai3-recomp-beta-1.tar.xz.sha256` (its checksum)
- The Deck has run the game-file and personal-data checks on the archive.

The launcher looks for exactly these names: one `.tar.xz`, and a file with the same name plus `.sha256`. Don't rename them.

## Steps

1. **Check the checksum yourself.** On the Deck, in Desktop Mode, open Konsole in the folder with the two files and run:
   `sha256sum -c budokai3-recomp-beta-1.tar.xz.sha256`
   It must say `budokai3-recomp-beta-1.tar.xz: OK`. If it says anything else, stop and tell the Deck.
2. In a browser (on the Deck, or on your Mac if you copied the two files across), go to
   **github.com/xxDFWxx/Budokai-3-Recomp/releases** and click **Draft a new release**.
3. **Choose a tag:** pick the existing tag (`beta-1`). Don't create a new one.
4. **Release title:** `Beta 1`. **Description:** paste the release notes.
5. **Attach the files:** drag both files into the box at the bottom ("Attach binaries"). Wait until both have finished uploading and show their full names.
6. Tick **Set as a pre-release** (every beta is a pre-release).
7. Click **Publish release**.

## Check it worked (2 minutes)

- The release page lists both files, plus GitHub's automatic "Source code" downloads.
- Click the `.sha256` file on the release page: the long number must be the same as the one the Deck gave you.
- Optional: ask the Deck to run the launcher's update check from an older version, to confirm it offers the new release.

## If something's wrong

- Wrong file uploaded: on the release page, click **Edit**, delete the file with the bin icon, and attach the right one.
- Wrong notes: **Edit**, fix them, then **Update release**.
- Never upload game files, disc images, generated code or anything from the `game/` folder.
