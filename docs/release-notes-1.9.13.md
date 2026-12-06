# Athelas 1.9.13

<a href="https://recomplauncher.com/game/athelas"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Fixes from your snapshots, and a change to how the games use your processor. Thank you!

Update with the launcher's **Update** button. Your settings, saves and achievements are kept.

## Fixed

- **The Third Age: Morgul Dispel drawing a figure as black spikes** (#127). Every figure in a battle is posed into
  one shared block of memory, sized for the console's 4:3 picture. A spell's effects plus the wider view could fill
  it, and the next figure was drawn over another's data. The block is now three times larger. If it ever fills up,
  the log says so.
- **The Third Age: the dark backing behind the minimap** (#119) was cut off at some camera angles in widescreen. It now
  turns and moves with the map.

## Changed

- **The games' own code runs one thread at a time, as it did on the Xbox**, while the port's work (drawing, sound,
  loading) still uses every core. The games were written for one processor; this removes a kind of rare glitch and
  crash that came from their threads running side by side. The "One processor core" and The Third Age's "Draw on a
  second core" options are gone: no settings needed.
- Snapshots (the \ key) record more about each drawn object, to find drawing bugs faster.
