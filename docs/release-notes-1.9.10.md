# Athelas 1.9.10

<a href="https://recomplauncher.com/game/athelas"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

One fix and better snapshots.

Update with the launcher's **Update** button. Your settings, saves and achievements are kept.

## Fixed

- **The Two Towers: the mission select in widescreen** (#111). 1.9.9's fix missed: the map's stars, glyphs and
  labels are drawn in 3D, and the widescreen camera was pulling them toward the middle. They now stretch with the map.

## Snapshots (the \ key)

- A snapshot now also saves small pictures of the screen while each frame is being drawn, and how each texture is
  read. This helps find problems that only show partway through drawing a frame (like #104's grey rectangles and
  #120's blurry characters). If you reported one of those, a new snapshot from 1.9.10 would help a lot.
- For 20 seconds after a snapshot, the log also notes what the game draws off screen each frame (for example the
  quest journal's pages while you turn them, #122).
