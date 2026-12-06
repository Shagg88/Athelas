# Athelas 1.9.15

<a href="https://recomplauncher.com/game/athelas"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

This update undoes two changes from 1.9.13 that made The Third Age worse, and fixes the minimap. Sorry about that,
and thank you for the reports!

Update with the launcher's **Update** button. Your settings, saves and achievements are kept.

## Fixed

- **The Third Age: characters drawn as spikes at Helm's Deep** (#135, #120). 1.9.13 changed how the games share the
  processor between their threads, and that broke Helm's Deep again. That change is undone.
- **The Third Age: the larger figure memory from 1.9.13 and 1.9.14 is undone.** The logs showed it never filled up,
  so it fixed nothing. The spell flicker (#127) is still being worked on.
- **The Third Age: the dark backing behind the minimap** (#119) now moves with the map at every camera angle,
  including the ones 1.9.13 missed.

## Changed

- Snapshots (the \ key) and the log record more about how characters are drawn, to find the spell flicker (#127).
