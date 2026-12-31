# Known issues

Things we know about in this beta. If you hit something that isn't listed here, please open an issue with what you were doing, your hardware and the log file.

## Performance

- **First launch:** the opening movie and the first fight may stutter briefly while graphics are prepared for the first time. Later starts are smooth.
- **Small dips in fights:** most fights begin with a short slowdown, and there can be the odd small dip mid-fight too. They last a few frames at most, and you may hear them as slightly distorted music or sound. The rest of the fight runs at 60. Beta 2 doesn't fix this yet; it is the top priority for a later beta.
- **Archipelago intro:** the picture can hitch for a moment at the last camera cut before the fight.
- **Entering the Dragon Universe overworld:** about 10 seconds slightly below 60 (55–58 fps) while the area loads, then a steady 60, widescreen included.
- **Saving in Dragon Universe:** the game slows down while the green "saving" box is on screen. The save itself is written correctly. Planned for a later beta.
- **3× resolution scaling:** can dip slightly below 60 in the heaviest stages. 1× and 2× hold 60 on the Steam Deck.
- **Steam downloads while you play** slow the game down: a game or update downloading in the background takes CPU time and disk speed, and fights can lag. Pause downloads in Steam (Downloads page) while playing.

## Graphics

- **Widescreen stretches the HUD:** health bars, ki bars and text are widened along with the 3D view.
- **Rare: in a fight the stage scenery can disappear for a while** (the fighters, sound and damage keep working), then come back. Seen once on a Steam Deck. If it happens to you, please report it with a log from Bug report mode (hold Select while starting > Settings).

## Movies

- **Other busy programs** (for example a web browser left running) can cause brief stutters in movies. Close them for the smoothest playback.
- **Heavy writing to the SD card can stall the opening movie** if your game files are on that card: during a big copy or a Steam download to it, the movie can slow down badly, the sound can break up, and the picture can flick between widescreen and 4:3. Switching to Game Mode can restart a paused download without you noticing. Pause the download or let it finish first. A normal install keeps the game on internal storage, so this only applies if you moved it.
- **Side bars around movies:** in the widescreen modes, movies are shown in their original 4:3 shape with bars at the sides, and so are the start-up logos. The bars go about a second and a half after a movie ends. If a movie stalls for longer than that, they can disappear and the picture is stretched until it carries on.
- **A brief hitch in the opening movie** at the fusion scene, just before Gogeta appears. One or two pictures there take slightly longer to decode than a frame lasts on the Steam Deck. It also happened in alpha-1.
- **A brief held picture about every 17 seconds:** the PS2 ran slightly under 60 Hz (59.94), and the port runs at exactly 60. Movies occasionally hold one picture to stay in sync with the sound. It's hard to spot.

## Controls

- No button rebinding yet.
- **Steam screenshots (Steam + R1) also press R1 in the game** for a moment, which can trigger a move in a fight. Take screenshots outside fights for now, or change Steam's screenshot shortcut in its controller settings.
- **Vibration on the Steam Deck** is felt through the trackpads, because the Deck has no rumble motors. It is lighter than on a normal controller.
- The Steam Deck's back buttons and trackpads don't do anything in the game by themselves. You can map the back buttons through Steam Input.
- **Restore defaults** in the quick menu also puts the picture shape back to 4:3 and the resolution back to 1x at the next start.

## Platforms and setup

- **Only tested on the Steam Deck.** Other Linux PCs with an AVX2 CPU should work but haven't been tested yet.
- **Setup takes 60–90 minutes** on a Steam Deck, because the game is compiled from your disc on your machine. A faster setup is planned.

## Versions

- Only the USA Greatest Hits release is supported. The original USA release and the European release are planned.
