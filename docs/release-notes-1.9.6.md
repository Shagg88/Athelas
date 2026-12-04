# Athelas 1.9.6

<a href="https://recomplauncher.com/game/athelas"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

PS2 saves for The Third Age, texture packs from the launcher, and a round of fixes from GitHub reports.

Update with the launcher's **Update** button. Your settings, saves and achievements are kept.

## New

- **Import a PS2 save into The Third Age** (#129). **Import a PS2 save...** on The Third Age's About page brings a save
  from the PS2 version (the save file taken off the memory card, or a .psu export) into one of your save slots, to
  play on from where you were. Make a save in the game first to use as the slot: it's replaced, and all your Third
  Age saves are zipped to your desktop before anything changes.
- **Texture packs on each Xbox game's Mods tab** (#121). Your installed packs are listed, each with a tick to turn it
  on or off and **Remove**. **Install a pack (.zip)...** puts a pack's zip in the right place for you, and **Get
  texture packs** lists known packs with their download page, starting with The128ReBits' HD Remaster for The Return
  of the King.
- **Play with compatibility settings** on each Xbox game's About page: one play with the safest settings (the
  console's frame rate and look, no frame generation, upscaler or texture packs), to see whether a problem comes from
  a setting. Your own settings aren't changed.
- **Sound in sped-up battles** (The Third Age, Gameplay tab): keeps the sound on while Battle speed speeds a battle
  up. Off by default; it can be a little choppy.

## Fixed

- **Blocky textures after long play on Vulkan** (#127): at high frame rates the Vulkan renderer ran out of texture
  filter settings, and from then on textures were drawn in blocks. They're now made again when they run out.
- **Controllers in DirectInput mode** (#131), such as a pad with its X/D switch on D, work in the games, not only in
  the launcher.
- **The Return of the King (Xbox) movies at high frame rates** (#123) no longer drop out of their movie look partway
  through.
- **Moving saves to Xbox saves** (#117) is safer: a copy to another drive is checked byte for byte before it's used,
  a folder Windows couldn't read to the end isn't counted as moved, and a TDATA folder that is a link is left alone.
- **Mouse wheel moves** (#115) no longer carry on after the F10 menu or switching windows.
- **Logs:** two plays started in the same second each keep their own log.

## Changed

- **Renderer:** Direct3D 12 is marked as recommended and Vulkan as not recommended. Direct3D 12 stays the default; if
  you picked Vulkan yourself, it's kept.
- **RecompLauncher** (#124): the games are named "The Lord of the Rings: ..." there (for cover art lookups), Easy
  Setup asks for each game's own disc, and each game's texture packs folder has a button.

## Known

- The Third Age: the Perfect Mode ring sits off its meter in widescreen, and shadows, the menus' fog and the battle
  menu's cursor speed (#96, #98, #99) are still being looked into.
