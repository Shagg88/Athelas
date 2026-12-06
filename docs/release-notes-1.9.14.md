# Athelas 1.9.14

<a href="https://recomplauncher.com/game/athelas"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A follow-up to 1.9.13's Third Age fix. Thank you for the snapshots!

Update with the launcher's **Update** button. Your settings, saves and achievements are kept.

## Fixed

- **The Third Age: fog and lighting lost after a spell's flicker** (#127, Shatter Armor on the Mumak). When the shared
  memory the battle figures are posed into ran out, the game also wrote just outside it, and the battle's haze and
  lighting could stay gone. 1.9.13 made that memory three times larger; now, if it still fills up, the extra request
  gets a spare section instead, so nothing outside it is ever damaged.
