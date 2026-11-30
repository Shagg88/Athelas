# Athelas 1.9.5

<a href="https://recomplauncher.com/game/athelas"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

One saves folder for the four Xbox games, a round of fixes from GitHub reports, and better mouse and keyboard play
in The Fellowship of the Ring.

Update with the launcher's **Update** button. Your settings, saves and achievements are kept.

## Changed

- **One saves folder for the Xbox games** (#117). The Two Towers, The Return of the King, The Fellowship of the Ring
  and The Third Age now keep their saves together in **Xbox saves** beside the launcher, laid out like the console's
  hard disk (each game under its own title ID), so a save sync tool needs one folder. Your saves are moved there by
  themselves when the launcher starts (and again before Play if a file was in use), one save at a time and never over
  a save already there. Each game's old folder is renamed **saves (moved to Xbox saves)** and kept, not deleted.
  **Back up saves** and **Restore saves** work on that game's saves as before, and older backups still restore.
- **The mouse turns as far at any frame rate.** Mouse aiming (and The Fellowship's mouse camera) read the mouse once a
  frame, so it felt slower the faster the game ran. The same movement now turns the same amount at 30, 60 or 144 fps.
  At 30 fps it turns half as far as before (as fast as at 60 fps); raise **Mouse sensitivity**, which now goes up to
  1000%, if you liked it quicker.
- **Each Xbox game keeps its own cache** in Xbox saves\cache. It starts empty, so the first loads after updating can be
  a little slower once.

- **Works with [RecompLauncher](https://recomplauncher.com/game/athelas)** (#124). The release carries a recomplauncher.json, so RecompLauncher can install and
  update Athelas, show each Xbox game as its own tile, take your disc image and back up your saves. Play there opens
  Athelas and starts the game through it, exactly as its own Play button does. Started by RecompLauncher, Athelas
  leaves updating to it; started any other way, nothing changes.

## Fixed

- **The Third Age in widescreen** (#119): chests, save points and scenery near the sides of the screen no longer
  vanish before the edge, and the minimap is whole.
- **The Third Age's button pictures** have no pink specks around them (#100): the game marks magenta as see-through,
  and that is now honoured as on the console.
- **The Fellowship of the Ring with keyboard and mouse** (#115):
  - the walk key walks (it stood still);
  - the mouse camera turns the right way left and right;
  - the mouse wheel and right click work in its menus;
  - long subtitles aren't cut off with Sharper text;
  - the Controls tab names B **Block**, the left trigger **Targeting mode** and the right trigger **Switch belt item**.
- **The mouse wheel can be bound to a move** on the Controls tab (wheel up and wheel down).
- **The Fellowship of the Ring no longer closes** when the game looks up a quest journal entry that isn't there yet
  (#122).
- **DLSS with frame generation** no longer sends each frame's settings twice (an error in the log every frame).
- **Save game textures** no longer saves every frame of a movie as a new picture.
- **README:** a link to The128ReBits' HD Remaster texture pack for The Return of the King (PC and Xbox) (#121).

## Known

- The Third Age: shadows, the menus' fog and the battle menu's cursor speed (#96, #98, #99) are still being looked into.
