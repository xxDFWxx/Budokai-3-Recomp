# Beta 1.1: release notes (DRAFT, not published)

For the GitHub release page. Players' wording; the maintainer edits as they like.

---

## Beta 1.1

A small update to Beta 1: a smoother opening movie, steadier sound, and quicker updates from now on.

### What's new

- **The opening movie no longer stutters while it loads.** The first time you started the game after switching the Deck on, the
  movie could slow down and the sound could break up, because the game waited for the drive. The movie is now read a little
  ahead in the background.
- **Steadier sound.** When a fight slowed down for a moment, the sound could crackle or wobble. The game now keeps a little more
  sound ready (0.2 seconds instead of 0.1) and corrects its speed more gently.
- **Updates build much faster.** An update now compiles only the files that changed, instead of nearly the whole game.

### If you prefer the old sound

Beta 1's sound reacts about 0.1 seconds sooner. To go back to it, set this launch option in Steam (right-click the game >
Properties > Launch Options): `PS2X_AUDIO_SYNC=classic %command%`

### Updating from Beta 1

1. Plug the Deck in and connect to the internet.
2. Start the game. The launcher offers Beta 1.1: choose **Update now**. (If you chose "Not now" earlier, hold Select while it
   starts and open **Updates**.)
3. Wait while it rebuilds the changed parts: about 10 minutes on a Steam Deck. Your saves are backed up first, and your saves and settings stay as they are.

New here? Follow the [install guide](INSTALL-STEAMDECK.md); the first build still takes 60-90 minutes on a Steam Deck.

### Not fixed yet

Fights can still dip for a moment at the start and now and then in the middle. See [KNOWN-ISSUES.md](../KNOWN-ISSUES.md).

---
