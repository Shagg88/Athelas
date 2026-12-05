Athelas
=======
By Shagg, with Claude (Anthropic).

An unofficial, free fan project that lets you play your own copies of four
Lord of the Rings games, in five versions, on a modern PC, all from one
launcher, Athelas (Athelas.exe - named after kingsfoil, the healing herb):

- The Return of the King (PC, 2003), through ROTK Fix: any screen size and
  refresh rate, smooth high frame rates, sharper graphics, and modern Xbox,
  PlayStation and Switch controllers.
- The Return of the King (Xbox), through its native PC port, ROTKXbox.exe.
- The Two Towers (Xbox), through its native PC port, TwoTowers.exe.
- The Fellowship of the Ring (Xbox), through its native PC port,
  FOTRXbox.exe.
- The Third Age (Xbox), through its native PC port, TAXbox.exe (early).

Not affiliated with or endorsed by Electronic Arts, New Line Cinema, Warner
Bros. or the Tolkien Estate. No game files are included: you need your own
copy of each game you play (the PC game installed, or your own Xbox disc as
an .iso or extracted files). ROTK Fix does not change or bypass the PC
game's copy protection. The Xbox ports skip the console's check for an
original Xbox disc, which a PC can't answer as it has no Xbox drive; they
don't decrypt or change the game's files.


QUICK START
-----------
1. Extract the .7z into a folder of its own, for example C:\Games\Athelas
   (Windows 11: right-click > Extract All; Windows 10: the free 7-Zip,
   7-zip.org). Not into a game folder.
2. Double-click Athelas.exe in that folder. That's the launcher.
   The first time (and once after each update) it asks you to confirm that
   the game files you use are your own: choose Accept. "Don't ask me again"
   with it ends the question for good.
   - No Athelas.exe after extracting? Your antivirus removed it (it isn't
     code-signed). Restore it from quarantine, add an exception for the
     Athelas folder, and extract again. See ANTIVIRUS WARNINGS.
   - "Windows protected your PC"? Click More info > Run anyway.
3. Pick a game's card and show the launcher your game: the installed Return
   of the King (PC), or your own US Xbox disc image (.iso) for the Xbox games.
4. Press PLAY. Always start the games from the launcher.
More detail: INSTALL, below.


REQUIREMENTS
------------
- Windows 10 or 11 (64-bit), or Linux / Steam Deck through Proton (see STEAM
  DECK AND LINUX).
- The Return of the King (PC): your own US copy, installed. A graphics card
  with a Vulkan 1.4 driver is recommended (most cards from 2016 on, with a
  current driver). Without one the game still runs through Windows' own (Wine's own under Proton)
  Direct3D 8, but sharpening, colour looks and texture filtering are off;
  the launcher's About tab shows which one you have.
- The Two Towers, The Return of the King, The Fellowship of the Ring and The
  Third Age (Xbox): your own US Xbox copy, and a graphics card with DirectX 12
  (recommended) or Vulkan (Graphics API on each game's Graphics tab; Vulkan only
  where Direct3D 12 doesn't work).
- ROTK (PC) 3D sound and EAX need Microsoft's free "Visual C++ Redistributable
  (x86)", which most PCs already have from other games. Without it the game
  plays its original sound, and the launcher's sound setting says so.
- A controller is optional: Xbox, PlayStation, Switch and most others work.
- Laptops and integrated graphics: on first start the launcher picks the
  lighter Balanced preset for you.


ANTIVIRUS WARNINGS
------------------
ROTK Fix works the way game mods have always worked: it puts its own
d3d8.dll and dinput8.dll next to the game and adjusts the game in memory
while it runs. Some antivirus programs distrust exactly that, and the files
aren't code-signed (signing costs money every year), so Windows SmartScreen
may say the launcher is "unrecognised" (click "More info", then "Run anyway").
- Each download has a .sha256 file next to it. To check your download: in
  PowerShell, run  Get-FileHash Athelas-<version>.7z  and compare the result
  with the .sha256 file.
- If your antivirus removes a file, restore it and add an exception for the
  game folder, or report the false positive to your antivirus maker.
ROTK Fix never connects to the internet and only changes files in the game
folder (and the game's settings file in Documents, with a backup).


INSTALL
-------
1. Extract the .7z into a folder of its own, for example C:\Games\Athelas
   (Windows 11 opens .7z files itself: right-click > Extract All; on Windows 10
   use the free 7-Zip, 7-zip.org), not into a game folder.
2. Run Athelas.exe (the launcher) and show it where your games are:
   - The Return of the King (PC): choose your installed game and press
     "Set up ROTK Fix here". This puts ROTK Fix's files (ROTKFix.dll,
     d3d8.dll, dinput8.dll, SDL3.dll and a ROTKFix folder) into the game's
     folder, next to rotk.exe - the game's own files aren't changed. If
     another mod's d3d8.dll or dinput8.dll is there, it is kept and put back
     when you remove ROTK Fix. A game in Program Files asks for Windows'
     permission.
   - The Xbox games: choose the folder you extracted the game to, or its disc
     image. Nothing is copied or changed there.
3. Choose your settings and press PLAY. Always start the games from the
   launcher from now on: it is where every setting lives, and it saves them
   for the game each time.
4. Optional: the About tab can put a shortcut to Athelas on the desktop and
   in the Start menu.

The first time you press Save or Play, the launcher adds the controller layout
to the game's Input.ini (the original is kept as Input.ini.original) and
updates the game's settings file in Documents (a copy of yours is kept).
ROTK (PC): player 1 plays with the controller when one is connected as you
press Play, and with the game's own keyboard and mouse controls when none is
(plug the controller in before pressing Play).


NEW VERSIONS
------------
When it starts, the launcher asks GitHub (or GitLab, when GitHub doesn't answer) for the number of the newest Athelas
release, and says so under the settings and on the About tab when a newer one
is out. Press "Update now" there: it downloads the new version from there,
checks it, installs it over this folder and starts again. Your settings, saves
and achievements are kept. Nothing about you or your games is sent, and
nothing is downloaded until you press it. Turn the check off on the About tab
("Look for new versions"). You can also update by hand: extract the new version
over this folder.

After an update or a new install over an old folder, Athelas checks its folder
at the next start: files an older version put there that the new one no longer
uses are moved into a folder named "Old files - safe to delete", so nothing
old can clash with the new version. Delete that folder whenever you like. Your
own files are never moved: games, saves, settings, texture packs, covers,
screenshots, logs and anything you added yourself.

Athelas is also on RecompLauncher, the free home for recompiled PC games:
https://recomplauncher.com/game/athelas


UNINSTALL
---------
Open the launcher, go to About, and press "Remove ROTK Fix". It removes every
ROTK Fix file from the game folder and puts the game's own files back. Saved
games, screenshots, achievements and texture packs are kept (the last two in
the ROTKFix folder). Then delete the launcher's folder. If you installed
an earlier version with Athelas-Setup, use "Uninstall Athelas" in Windows' Apps
list instead: it removes only the files Athelas put there (not your settings,
saves or the mods' .ini files).


YOUR GAMES ON THE CAROUSEL
--------------------------
Athelas opens on your games as boxes. Turn the carousel with the arrow keys,
the D-pad or stick, the mouse wheel, or a click on a box at the side. Play
starts the game in front; Settings opens its page (Library there goes back).
With a controller: A plays, X opens Settings, Y gets box art.
- Box art: "Get box art" downloads the original box covers, full size, from
  the LaunchBox games database (any it can't get: the small ones from
  RetroArch's collection) into the covers folder beside Athelas. Your own
  scans there are used first: fotr.png, tt.png, rotk.png, ta.png (or .jpg).
  Without either, each box shows a cover made from the game's own art.
- The Return of the King is one box for both versions: with both, Athelas asks
  PC or Xbox, and can remember the answer ("Ask which version" undoes it).


YOUR SAVES, LOGS AND THE LAUNCHER'S WINDOW
------------------------------------------
On each game's About tab:
- Back up saves: a copy of that game's saves in a zip on your desktop.
  Restore saves puts one back; your current saves are zipped first
  ("... before restore ..." on the desktop), so nothing is lost.
- The four Xbox games keep their saves together in "Xbox saves" beside the
  launcher (one folder for a save sync tool such as RecompLauncher), each
  under its own title ID, as on the console's hard disk.
- Open logs: Athelas keeps one folder per play in its Logs folder (the log,
  the exit code and what it means, any crash report), the newest 15.
- Clear shaders (Xbox ports): the saved shaders are set aside (renamed, not
  deleted); the next start builds them again, with some stutter at first.
- Desktop shortcuts: one for Athelas and one for each game (it opens Athelas
  and starts that game, with its settings). To pin one to the taskbar,
  right-click the shortcut and choose Pin - Windows doesn't let programs do it.
The window: drag a corner or maximise it and everything grows with it. F11,
or LT + RT together on a controller, switches fullscreen from any screen.
"Borderless window" hides the title bar (Athelas then has its own minimise,
maximise and close buttons). On a small screen like the Steam Deck's it
starts maximised and borderless.
The launcher's language: asked on first start; change it under "This window"
on any game's About tab. English, Spanish, French, German, Italian,
Portuguese (Brazil), Polish, Russian, Japanese, Chinese (Simplified), Korean.
The translations are in the lang folder; corrections are welcome as a GitHub issue.
The play time of the PC game is counted too: Athelas now waits, hidden,
while it plays, and closes when it does.


MODS (THE RETURN OF THE KING, PC)
---------------------------------
The Mods tab on the PC game's page: "Add a mod (.zip)" adds a mod.
- A data mod (files laid out like the game's own, in a Data folder) goes
  into its own folder, ROTKFix\mods\<name>\Data. The list under Data mods
  has a tick for each, and Up / Down: they are used top to bottom, and where
  two change the same file the lower one wins. Your game's own files are
  never changed; Remove puts a mod in the Recycle Bin.
- A code mod (a .dll and its .ini) is a program that runs inside the game:
  Athelas asks first, and adds it only if you say so. Only add code mods you
  trust. Tick one in the list to turn it on.
Valar Boons comes with Athelas, switched off: the blessings of Manwe,
Varda and Aule on the number keys 1-3 (4 all of them, 0 resets); see
ValarBoons.ini. Loose files in ROTKFix\mods\Data (the older way) still work,
under the data mods in the list.


WHILE PLAYING
-------------
  \                    Snapshot for a bug report: the screenshot and everything
                       needed to look into a problem, in ROTKFix\captures.
                       Press it the moment you see a problem, then use Report
                       a problem in Athelas. The game pauses for a moment.
  Print Screen         Screenshot (saved to the Screenshots folder)
  [                    Sharpening on/off, to compare
  ]                    Next colour look


THE TWO TOWERS (XBOX)
---------------------
An unofficial native PC port of the original Xbox game (US release),
recompiled for Windows, in the TT-Xbox folder and started from Athelas.
It plays as on the Xbox by default. Options include widescreen up to 32:9
ultrawide, frame rates up to 240, render resolution up to 300%,
anti-aliasing, texture filtering, sharpening and HDR, menus that fill the
screen with smooth upscaling, movie display modes, controller remapping and
adjustable damage for each side.
- Supported: the US Xbox release, as a disc image (.iso or .xiso) or the extracted
  files. Other releases are recognised and you're warned before they start;
  they will most likely crash.
- Keyboard and mouse or controller (see KEYBOARD, MOUSE AND THE IN-GAME
  MENU below).
- Button pictures (Controls tab): the game's hints and menus show Xbox,
  PlayStation, Nintendo, Steam Deck or Steam Controller buttons, or the
  keyboard's keys. Auto follows what you play with. The same in all four
  Xbox ports.
- Unlock all levels and characters (Gameplay tab): every level, Isildur and
  the extras from the start, as once the game is beaten. Your saved progress
  isn't changed.
- Play as Gandalf or Boromir: in the Gates of Moria and Balin's Tomb, the
  hero screen has Gandalf and Boromir after Aragorn. Each plays with his own
  model, walk and run; Gandalf's ranged attack is a blast of light.
- Translation subtitles (Gameplay tab, Language): the game's menus, prompts
  and descriptions translated at the bottom of the screen, in German, French,
  Spanish, Italian, Brazilian Portuguese, Polish, Dutch, Swedish or Russian
  (our own translations). The game's own text and voices stay English.
- Settings: on the launcher's Two Towers page (or in TT-Xbox\settings.toml);
  the ones that take effect at once are also in the in-game menu (F10).
  Its saves are in Xbox saves\E\UDATA\45410010.
- The game's own files are only read, never changed.
- Needs Windows 10 or 11 (64-bit) and a graphics card with DirectX 12 or
  Vulkan.

Keys while playing: see KEYBOARD, MOUSE AND THE IN-GAME MENU below.

Reporting a problem: see REPORTING A PROBLEM below. The log is TT-Xbox\tt.log,
and after a crash the newest Game.<date>_<time>.dmp in TT-Xbox\CrashDumps.


THE RETURN OF THE KING (XBOX)
-----------------------------
An unofficial native PC port of the Xbox version, in the ROTK-Xbox folder and
started from Athelas. It has its own settings page, laid out like The Two
Towers' and Fellowship's (since 1.5.1; your earlier choices are brought over
from ROTKFix.ini the first time), with frame rates up to 240, widescreen, and
fixes for slowdowns and vanishing enemies at high frame rates.
- Needs your own Xbox disc dump: the extracted folder or an .iso (US
  release). Nothing in it is changed.
- Sharper text and menus: if you also have The Return of the King (PC), its
  larger fonts and menu pictures are used (Graphics tab). Not required.
- Needs Windows 10 or 11 (64-bit) and a graphics card with DirectX 12 or
  Vulkan.
- Co-op: two players on one screen, with two controllers (or a controller
  and the keyboard); it can also be played online, built in (experimental)
  or by streaming (see PLAYING CO-OP ONLINE).
- Keyboard and mouse, an in-game settings menu (F10), and pausing in the
  background: see KEYBOARD, MOUSE AND THE IN-GAME MENU below. With no
  controller plugged in, the game's hints show the keys.
- Gameplay tab: damage taken, enemy damage, every level and character
  unlocked, and the game's own cheats as switches. All off by default.
- Eowyn instead of Faramir (Gameplay tab): Éowyn takes his place on the
  character select, on the HUD and in every level he plays, with his moves
  and bow. She is made from her own model in your game files when the game
  starts. She has no voice of her own, so she fights quietly.
- Translation subtitles (Gameplay tab, Language): the menus, prompts and
  spoken lines in the same nine languages as The Two Towers.
- Known issue: the picture is darker than the PC version because it keeps the
  Xbox's brightness curve: raise Brightness to about 1.2-1.3 to match.

Its saves are in Xbox saves\E\UDATA\4541003e.

Reporting a problem: see REPORTING A PROBLEM below. The log is
ROTK-Xbox\rotkx.log, and after a crash the newest .dmp in ROTK-Xbox\CrashDumps.

THE FELLOWSHIP OF THE RING (XBOX)
---------------------------------
An unofficial native PC port of the Xbox game (US release, 2002), in the
FOTR-Xbox folder and started from Athelas.
- Needs your own Xbox disc dump: the extracted folder or an .iso (US
  release). Nothing in it is changed.
- It plays as on the Xbox by default: 30 fps and the console's 4:3. Options:
  frame rates up to 240 (the game keeps its normal speed), widescreen (the
  game's own 16:9 mode, with a wider view and its HUD laid out for it, and
  up to 21:9 and 32:9 ultrawide, see WIDE AND ULTRAWIDE SCREENS), field of
  view,
  render resolution, anti-aliasing, texture filtering, sharpening, HDR, the
  Original / Balanced / High / Ultra presets, skip the opening logos, and
  sharper, upscaled cutscenes with the movie display modes.
- Sharper text (Graphics tab): the game's text drawn at three times its size,
  so menus, hints and dialogue stay sharp at high resolutions.
- Game text language (Gameplay tab): the game's menus, hints, items, quest
  journal and dialogue text in German, French, Spanish, Italian, Brazilian
  Portuguese, Polish, Dutch, Swedish or Russian (our own translations), in
  place of the English. The voices stay English. Polish and Russian use free
  open fonts for the letters the game's own fonts lack.
- Difficulty (Gameplay tab): the damage you take and the damage your hits
  do, each as a share of the game's own.
- Cheats as switches: the game's own secret codes for infinite health,
  spirit, ammunition and Ring.
- Achievements: one for each part of the journey and one for the whole
  story (see ACHIEVEMENTS).
- Controls tab: the controller's buttons, named after the game's own moves,
  and Button pictures: the hints and menus show Xbox, PlayStation, Nintendo,
  Steam Deck or Steam Controller buttons, or the keyboard's keys (Auto
  follows what you play with).
- Invert camera (Controls tab), up/down and left/right, and Mouse camera:
  the mouse turns the camera.
- Needs Windows 10 or 11 (64-bit) and a graphics card with DirectX 12 or
  Vulkan.

Settings: on the launcher's Fellowship of the Ring page (or in
FOTR-Xbox\settings.toml). Its saves are in Xbox saves\E\UDATA\56550004.

Reporting a problem: see REPORTING A PROBLEM below. The log is
FOTR-Xbox\fotrx.log, and after a crash the newest .dmp in FOTR-Xbox\CrashDumps.

THE THIRD AGE (XBOX)
--------------------
An unofficial native PC port of the Xbox game (US release, 2004), in the
TA-Xbox folder and started from Athelas. It is the newest of the ports and
still being polished: please report anything that goes wrong.
- Needs your own Xbox disc dump: the extracted folder or an .iso (US
  release). Nothing in it is changed.
- It plays as on the Xbox by default: 30 fps and the console's 4:3. Options:
  frame rates up to 240 or Unlocked (the game keeps its normal speed),
  widescreen and ultrawide (see WIDE AND ULTRAWIDE SCREENS), the HUD at the
  screen's edges, field of view, draw distance, render resolution,
  anti-aliasing, texture filtering, sharpening, upscaling, the Original /
  Balanced / High / Ultra presets, skip the opening logos or all videos, and
  movie zoom for the films.
- Sharper text (Graphics tab): the game's text redrawn sharp at high
  resolutions.
- Battle speed (Gameplay tab): battles at 2x, 3x or 4x, back to normal as
  soon as the battle ends. F9 (or Back + a stick click) is fast forward at
  any time.
- Difficulty (Gameplay tab): the damage you take and the damage enemies
  take, each as a share of the game's own. A blow that would fell its target
  at the normal damage still does: the settings change how many blows a
  fight takes.
- Unlock Evil Mode for every save, and cheats as switches: invulnerable and
  infinite AP.
- Invert camera (Controls tab), up/down and left/right.
- Button pictures: Xbox, PlayStation, Nintendo, Steam Deck, Steam Controller
  or the keyboard's keys (Auto follows what you play with).
- Achievements (see ACHIEVEMENTS).

Settings: on the launcher's Third Age page (or in TA-Xbox\settings.toml).
Its saves are in Xbox saves\E\UDATA\4541005f.

Reporting a problem: see REPORTING A PROBLEM below. The log is
TA-Xbox\ta.log, and after a crash the newest .dmp in TA-Xbox\CrashDumps.


KEYBOARD, MOUSE AND THE IN-GAME MENU (the Xbox ports)
-----------------------------------------------------
Keyboard and mouse work as well as a controller, as player 1 or player 2
(Controls tab). The keys are the PC version of The Return of the King's:
  W A S D              Move (hold Left Alt to walk)
  Left mouse / Enter   Speed attack; in the menus, Enter goes on (and "press
                       start")
  Right mouse          Fierce attack
  Space / middle mouse Killing move
  Q                    Parry
  Left Ctrl / Bksp     Physical attack (Knock back), and back in menus
  Left Shift           Ranged attack
  Tab                  Jump back
  E                    Action (The Return of the King)
  F5                   Special ability (The Return of the King)
  Esc                  Pause; in the menus, back
  Arrow keys           Menus
In The Fellowship of the Ring the same keys press the same Xbox buttons (Left
mouse / Enter is A, Attack; Left Ctrl is B, Block; and so on); the Controls
tab names each one's move. Each key can be changed on the launcher's Controls
tab: click a move, then press the key or mouse button (the mouse wheel's up
and down can be chosen too). In The Fellowship the walk key walks, and the
mouse turns the camera ("Mouse camera").

Keys while playing:
  F10                  Settings menu (the game pauses)
  \                    Snapshot for a bug report: the screenshot (also in the
                       Screenshots folder) and everything needed to look into a
                       problem, in the captures folder beside the game's log.
                       Press it the moment you see a problem, then use Report
                       a problem in Athelas. The game pauses for a moment.
  F1                   Hide or show the HUD
  [                    Sharpening off/on
  ]                    Next colour look
  F8                   Texture packs off/on, to compare
  F7                   A pair of screenshots, with and without texture packs

The mouse: hold the ranged attack (Left Shift) and move the mouse to aim
("Mouse aiming", with a sensitivity setting from 10 to 1000%; the same
movement turns as far at any frame rate). In the game's menus the mouse
wheel moves up and down, a left click chooses and a right click goes back
("Mouse in the menus"). Both are on the Controls tab.

F10, or Back + Start on a controller (Share + Options on PlayStation), opens the settings menu
over the game, which stands still behind it. It holds the settings that take
effect at once (picture, controls, field of view, damage) and saves them when
it closes (F10, Esc, B or Start). LB and RB, or Page Up and Page Down, change
its page.

In the background: "Pause in the background" (Display tab) stops the game,
picture and sound, while another window is in front, and it carries on where
it was when you come back. "Mute in the background" only silences it. Both
are off by default. "Controller in the background" (on by default) lets
controllers keep playing while another window is in front; turn it off so
they only reach the game while its window is.


ACHIEVEMENTS (all four games)
-----------------------------
Each game has a set of achievements of its own: The Two Towers 14 (every
level, and the secret mission), The Return of the King 29 on both PC and Xbox
(every level, every hero, co-op, a hero at level 10, enemies defeated). They
are earned as you play, and what your saves already hold counts too, so an
old save earns the levels it has finished the first time you play. The
Fellowship of the Ring has 8: one for each part of the journey (the Shire,
the Old Forest, Bree, Weathertop, Rivendell, Moria, Lothlorien), earned when
you reach the next, and one for the whole story. The Third Age has one for
each area you come through, deeds for enemies defeated, and Fate.

A note shows in the bottom right corner when you earn one ("Achievement
notes", Gameplay tab; on the PC version with the Vulkan renderer, the
default). The launcher's Gameplay tab lists them, earned and not, and the
in-game menu (F10) has an Achievements page in the Xbox ports. They are kept
in achievements.txt: in the ROTKFix folder in the game folder for the PC
version, and in the TT-Xbox, ROTK-Xbox, FOTR-Xbox and TA-Xbox folders for
the ports. They are
only kept on this PC; nothing is sent anywhere.


COMMON PROBLEMS
---------------
The game won't start, or the launcher says it's another release
  Athelas plays the US Xbox releases only (see SUPPORTED GAME VERSION). A
  different release is named before the game starts; "Start anyway" tries
  it, but it may not work. Check the disc image isn't damaged: dump it again
  if in doubt.
Black screen, crash at the start, or "no DirectX 12"
  Update your graphics driver first. Then try the other Graphics API on the
  game's Graphics tab (Direct3D 12 or Vulkan). A card without either can't run
  the Xbox games. On Steam Deck and Linux see STEAM DECK AND LINUX.
Dragging a game onto the launcher shows a "no" sign
  Fixed in 1.9.4. On older versions: start the launcher normally, not "as
  administrator".
No sound (The Return of the King, PC)
  Install Microsoft's "Visual C++ Redistributable (x86)" (see REQUIREMENTS).
  For the other games check Windows' default sound device, then restart the
  game.
The game runs too fast or stutters
  Choose a frame rate your screen can keep up with (or the Original preset),
  and check fast forward isn't on (F9).
The controller does nothing, or moves two players
  Turn off Steam Input (or other controller remapping programs) for Athelas,
  and on the Controls tab check which controller is player 1.
My saves are gone after updating
  Saves are kept beside the launcher (see YOUR SAVES, LOGS AND THE
  LAUNCHER'S WINDOW); earlier saves in a game's own folder are brought over
  at the first Play. Since 1.9.5 the four Xbox games share one folder,
  "Xbox saves" beside the launcher, laid out like the console's hard disk;
  each game's old saves folder is moved in by itself and renamed
  "saves (moved to Xbox saves)" (kept, not deleted). Use Back up saves
  before big changes.
Anything else: REPORTING A PROBLEM below.


REPORTING A PROBLEM
-------------------
The quickest way: on the launcher's About tab, press "Report a problem"
(the same button is offered after a crash). It puts the logs, the settings,
the newest crash dump of each Xbox port and a description of your PC
(Windows, processor, graphics card and driver, screens, controllers) into one
zip in the Reports folder beside Athelas.exe, shows it, copies the report's
and opens a new issue on GitHub with those details filled in. Write what
happened and what you did just before, and drag the zip into the box.
Athelas sends nothing itself; your Windows user name is taken out of the
files, but the folder names where your games are stay. A free GitHub account
is needed.

For a bug that's hard to pin down, set Logging (each Xbox game's Gameplay
tab, under More, or the in-game menu) to Detailed or Full diagnostic before
you play, make the bug happen, then report it. Detailed adds every button you
press and every game file opened (and in The Third Age, each blow in battle);
Full diagnostic adds everything else, with frame times each second. Set it
back to Normal afterwards: the logs get large.

By hand: open an issue at https://github.com/Shagg88/Athelas/issues and
attach the log:
  The Return of the King (PC)    ROTKFix.log in the game folder
  The Return of the King (Xbox)  ROTK-Xbox\rotkx.log
  The Two Towers                 TT-Xbox\tt.log
  The Fellowship of the Ring     FOTR-Xbox\fotrx.log
  The Third Age                  TA-Xbox\ta.log
After an Xbox port crashes, also the newest .dmp file in its CrashDumps folder,
zipped first (right-click > Compress to ZIP file).


TEXTURE PACKS
-------------
ROTK Fix can swap any of the game's textures for a PNG of your own. It
includes no game art: packs are made from your own copy.
- Making a pack: on the launcher's Graphics tab, tick Save game textures, and
  play. Every texture is saved once as a PNG in ROTKFix\textures\dump as the game
  loads it, named <width>x<height>_<16-character code>.png. A level loads all
  its textures when it starts, so starting each level once is enough.
  Untick it when you have what you need. While saving, the log lists the
  pictures each screen draws in 2D (HUD, menus), to find them in the dump.
- Using a pack: put the edited or upscaled PNGs in ROTKFix\textures\replace
  (subfolders are fine; Open folder on the Graphics tab goes there). The game
  uses them the next time it starts, while Use texture packs is ticked. A file
  can be any size, but should keep the original's shape, and its name must
  end with the original's 16-character code; anything before it is free,
  for example hud_health_256x64_0123456789abcdef.png.
- The game's fonts (the textures the letters are drawn from) can be replaced
  for sharper text, with two rules: exactly 2 or 4 times the dumped size (a
  1024x1024 font as 2048x2048 or 4096x4096), and a PNG or an uncompressed
  (A8R8G8B8) DDS, not DXT. ROTK Fix paints its button pictures into it at that
  size. Keep the letters where they are (a plain 2x or 4x upscale does) and the
  empty rows below them empty. 2x is the one to start with: a 4x font takes
  64 MB and is read again with every level. The game has two sets of fonts
  and picks one by screen resolution, so dump them at the resolution you
  play at (a pack for every resolution needs both sets). For each font with
  a replacement, the log says whether it is drawn from it. (Older dumps may also hold a copy of each font with the button pictures in
  it: that copy is never replaced; use the one without them.)
The movie picture and the screen effects cannot be replaced.
- Packs made by players: The Return of the King: Definitive Edition's HD
  Remaster by The128ReBits, for both The Return of the King on PC (ROTK
  Fix) and The Return of the King Xbox, in a compressed and an ultra
  version: https://www.moddb.com/mods/the-return-of-the-king-definitive-edition-by-the128rebits/downloads
  (put it in textures\replace).


FSR, DLSS AND XESS (THE XBOX PORTS)
-----------------------------------
The Two Towers, The Return of the King (Xbox) and The Fellowship of the Ring can
draw the game smaller and rebuild a sharp, smooth picture from several frames:
faster, and it smooths jagged edges as well. Pick it in Athelas, the game's
Graphics page, Upscaler (or in the game with F10):
- AMD FSR: any graphics card (FSR 4 on the newest Radeon cards, FSR 3.1 on the
  others, NVIDIA and Intel included).
- NVIDIA DLSS: GeForce RTX cards. Takes effect the next time the game starts.
- Intel XeSS: any graphics card (best on Intel Arc).
Upscaler quality sets how much smaller the game is drawn: Native keeps the full
size and only smooths (DLAA with DLSS), Quality is the best balance,
Performance and Ultra performance are fastest. While one is on it replaces
Render resolution and Anti-aliasing. Not on Windows on ARM. The files are in
the upscalers folder, under AMD's, NVIDIA's and Intel's own licences; the log
says why when one can't be used on your PC.
Frame generation (experimental) shows made-up frames between the drawn ones in
3D scenes, using the chosen upscaler's own: FSR's or XeSS's on any card, DLSS's
on GeForce RTX 40 and 50 cards. Frame generation amount: 2x everywhere, 3x and
4x with DLSS on RTX 50 cards or XeSS on Intel Arc. It adds a little delay to
the controls and takes effect the next time the game starts.


PLAYING CO-OP ONLINE
--------------------
Both Return of the King games have two-player co-op on one PC (The Two Towers
is single-player). There are two ways to play it with a friend over the
internet.

Built in: The Return of the King (Xbox), experimental
Both of you run the game on your own PC and only your controller presses go
between you, so it looks and sounds as sharp as playing alone. You both need
the same Athelas version and your own US copy of the game.
1. Player 1 (the host): on the game's Network tab set "Online co-op" to
   "Host (player 1)" and press Play. A small window shows an address, like
   203.0.113.7:47100. Send it to your friend. If Windows asks whether the
   game may use the network, allow it.
2. Player 2: on the Network tab set "Online co-op" to "Join (player 2)",
   paste the address into "Friend's address" and press Play.
3. The games connect, player 1's save and settings are copied to player 2
   (player 2's own saves aren't touched) and both games start together.
4. Start co-op in the game as you would with two controllers on one PC. Each
   of you plays with your own controller (or keyboard).
Good to know:
- Player 1's router is asked to open the port by itself. If the window says
  it couldn't, forward UDP port 47100 to player 1's PC in the router's
  settings (search the web for your router's model and "port forwarding").
  If that isn't possible on either side, use streaming instead (below).
- Playing in the same house? Player 2 types the home-network address the
  window also shows (like 192.168.1.20:47100) instead.
- Athelas must be in a folder you can write to (not Program Files): player 2's
  copy of the save goes beside the game.
- Both PCs must be the same kind: a Windows on ARM laptop can't join a regular
  PC (or the other way round).
- So both games stay the same, a few things follow player 1 or are left out
  for the session: widescreen is 16:9 for both (other screen shapes get
  bars), and the Journey page's virtues and Fellowship bonus are off. Each of
  you keeps your own screen, sound, buttons, keyboard and mouse settings;
  the Graphics tab follows player 1.
- The progress you make is kept in player 1's save. Player 2 earns
  achievements only for levels completed during the session.
- Co-op plays at 30 or 60 frames a second (a higher setting plays at 60).
- Player 2's copy of player 1's save goes in an "online-session" folder beside
  the game; the one from the session before is moved into "DELETE ME" (you
  can delete that folder whenever you like).
- Opening the in-game menu (F10) pauses both games; the other player sees
  "Waiting for player ...". Difficulty and cheat changes wait for the next
  start.
- If one of you leaves, the other carries on alone. If a message says the two
  games no longer match, start the session again.
- Set "Online co-op" back to "Off" afterwards to play as usual.

Streaming: both Return of the King games
Only your PC needs the game: your friend sees your screen with a short delay,
and their controller arrives as a second controller and plays player 2.
- Parsec (parsec.app): both of you install it. Your friend connects to your
  PC, and you allow their controller. Works with both games.
- Steam Remote Play Together: in Steam, add Athelas.exe as a non-Steam game
  ("Add a Game" > "Add a Non-Steam Game"), start it from Steam, then invite a
  friend from the Steam overlay (Shift+Tab). Your friend needs Steam, not the
  game. Steam only promises this for its own games, so if the invite option
  doesn't appear, use Parsec.
Then pick Co-op in the game's menu. For the PC game, check that "Player 2
(co-op)" on the launcher's Controls tab is set to "Second controller" (the
default).


WINDOWS ON ARM (SNAPDRAGON LAPTOPS)
-----------------------------------
The one download is for every PC: it also has native ARM64 builds of
the Xbox ports (TwoTowers-arm64.exe, ROTKXbox-arm64.exe, FOTRXbox-arm64.exe, TAXbox-arm64.exe),
which the launcher starts by itself on an ARM PC (the About tab then says
"ARM64 build"). If the
ARM64 builds in the folder are from another version, the launcher runs the
usual ones instead and offers to install the right ARM64 builds on the About
tab.

ROTK on PC itself is a 32-bit Intel program, so on ARM it always runs through
Windows' translation; ROTK Fix works with it the same.
If ROTK on PC crashes at random on an ARM PC, make Windows' translation
stricter for it: right-click rotk.exe in the game folder, Properties >
Compatibility > Change emulation settings (under Windows on Arm), choose "Use
advanced settings" and set Multi-core settings to "Strict multi-core
operation" ("Very strict" if it still happens). The game runs a little
slower that way. Choose Default there to undo it.

If an Xbox port crashes at random on an ARM PC, turn on "One processor core"
at the bottom of its Graphics tab (shown on ARM PCs only): the game's threads
then take turns on one core, as they did on the Xbox. A little slower; tell
us if it helps.


STEAM DECK AND LINUX
--------------------
The games run through Proton, Steam's Windows layer. This has been tested
on Linux in a setup like the Deck's (1280x800, Proton's graphics layers), and
players have reported The Two Towers working on a real Deck. More reports are
welcome.
1. In Desktop Mode, extract the Athelas .7z (Ark opens it) into a folder of its own, for example
   /home/deck/Games/Athelas.
2. In Steam: Games > "Add a Non-Steam Game to My Library", choose Athelas.exe.
   Then its Properties > Compatibility: tick "Force the use of a specific Steam
   Play compatibility tool" and pick the newest Proton.
3. Start it from Steam (Game Mode works too) and show it your games:
   - The Xbox games: your disc images (.iso) or extracted folders, anywhere on
     the Deck or an SD card.
   - The Return of the King (PC): a folder with your installed game, for
     example copied from a Windows PC. Athelas sets ROTK Fix up there and tells
     Proton to use its files; no launch options are needed. The original disc
     release's copy protection can't run under Proton, so that copy won't start.
- Controls: the Deck's controls work as an Xbox controller in every game
  and in Athelas (the touchscreen and trackpads also work in Athelas).
  In Athelas: the D-pad moves, A chooses, B goes back, LB / RB change tab,
  Menu plays and View saves; the line under the summary reminds you.
- The Balanced preset suits the Deck; 60 fps is a good target for battery life.
- One game straight from Steam: add Athelas.exe again for that game and give
  it a launch option (Properties > Launch options): --play fotr, --play tt,
  --play rotk-xbox, --play rotk-pc or --play ta. It opens Athelas and starts
  that game with its settings.
- Steam Input off for a game, with another controller plugged in: the Deck's
  own controls are then left out (they can't be told apart from Steam's
  virtual pad). To keep them, set the launch option
  XBE_KEEP_STEAM_PAD=1 %command%
- Save backups ("Back up saves") go to the Backups folder beside Athelas
  (the Windows desktop under Proton is hidden inside Steam's folders).

OTHER LINUX (WINE, LUTRIS, BOTTLES)
Proton is the easiest way. With plain Wine (10 or newer), Lutris or Bottles:
- The Xbox games need DirectX 12 through vkd3d-proton (Lutris and Bottles
  install it with DXVK; for plain Wine, install vkd3d-proton and DXVK, e.g.
  with winetricks). Without it Wine's own DirectX 12 is used, or the game's
  Vulkan renderer, which has no upscalers or frame generation (the game says
  so in a corner).
- ROTK Fix's Vulkan renderer (DXVK) needs Vulkan 1.4, which Wine shows from
  version 10; with older Wine the PC game uses Wine's own Direct3D 8.
- Chinese, Japanese and Korean text in Athelas needs the Noto Sans CJK fonts
  installed on the system.


MAC
---
Athelas and the games are Windows programs. On a Mac (Apple Silicon or Intel)
they run through CrossOver (codeweavers.com; a free trial, then paid), which
turns Windows and DirectX 12 into macOS and Metal. They have been tested in a
Wine setup like CrossOver's on Linux, not yet on a real Mac: reports are very
welcome (see REPORTING A PROBLEM; the game's log says "on Wine ... on macOS").
1. In CrossOver, make a new bottle for Windows 10 64-bit.
2. Extract Athelas (the usual .7z) into a folder of its own,
   then in CrossOver use Run Command and choose Athelas.exe in that bottle.
   CrossOver can save it as a launcher for next time.
3. Show Athelas your games:
   - The Xbox games: your disc images (.iso) or extracted folders, anywhere on
     the Mac (your Mac's folders are reachable from the bottle).
   - The Return of the King (PC): install the game into the same bottle, then
     choose its folder. As under Proton, the original disc release's copy
     protection may not run there.
- Keep DirectX 12 games on Apple's D3DMetal in the bottle's settings (the
  default for DirectX 12 in current CrossOver versions). Without it the games
  use their Vulkan renderer, which has no upscalers or frame generation (they
  say so in a corner of the screen).
- The Return of the King (PC) runs with Wine's own Direct3D 8 on a Mac: the
  Vulkan renderer of ROTK Fix (DXVK) needs a Vulkan feature Macs lack, so its
  Vulkan-only options (sharpening, colour looks, filtering) are greyed out.
- To open the .7z on a Mac, use The Unarchiver or Keka (both free).
- The ARM64 builds are for Windows on ARM PCs: on a Mac the usual (x64) builds
  are the ones to use; Athelas picks them by itself.


WIDE AND ULTRAWIDE SCREENS
--------------------------
The game world fills any screen shape, from 4:3 to 32:9: you see more at the
sides instead of a stretched picture.
Menus, text and the HUD fill the screen up to 16:9. On wider screens they stay
16:9 in the middle, so text is not stretched; full-screen shading, fades and
the pause screen still reach the edges.
The trailer keeps its 4:3 shape with black bars. Story cutscenes and the
opening logos fill the width on 16:9, and the height on wider screens.
The Fellowship of the Ring (Xbox) does the same with widescreen on: the world
reaches the sides of a 21:9 or 32:9 screen, and its HUD and menus stay 16:9 in
the middle (the menus with bars at the sides). Its films keep 16:9 at most.
To try an ultrawide shape on a normal monitor, set Display mode to Windowed:
the Resolution list then also offers window sizes such as 2560 x 1080 (21:9)
and 1280 x 800 (16:10, the Steam Deck's).


SUPPORTED GAME VERSION
----------------------
The launcher checks your rotk.exe and shows "Game v1.0" when it is supported.
If it says "Unknown game version", please report it with your rotk.exe's size.
ROTK Fix does not change or bypass the game's copy protection.

The Xbox ports were made from the US releases. Another release (another
revision of the disc, or a modified copy) makes the launcher ask whether to
start it anyway: it may well work, but it hasn't been tested and could crash.

Installed from the original disc? Its SafeDisc copy protection needs an old
Windows driver that Windows 10 and 11 block, so the game will not start on its
own. Install SafeDiscShim (https://github.com/RibShark/SafeDiscShim), a free
tool that stands in for that driver, put the disc in the drive, and press
Play. The disc version asks to run as administrator: allow the Windows prompt.
If you play from an image of your own disc, mount it in a virtual drive before
pressing Play. The launcher shows "Disc version (protected)" for this copy.


MOVIE SUBTITLES (the Xbox ports)
--------------------------------
The games have no subtitles for their film clips. The ports show them from
subtitle files you add: an .srt file (the common SubRip format, UTF-8) named
as the movie, in the subtitles folder of that game's port (TT-Xbox,
ROTK-Xbox, FOTR-Xbox or TA-Xbox; the Graphics tab's Movies section has a button that
opens it). The log names each movie as it starts ("subtitles: ... the movie
fmv_2"). "Movie subtitles" on the same tab turns them off.


WHERE YOUR SETTINGS ARE
-----------------------
The Return of the King (PC): ROTKFix.ini in the game's folder.
The Return of the King (Xbox): ROTK-Xbox\settings.toml. (Up to 1.5 it shared
ROTKFix.ini with the PC version; 1.5.1 brings those settings over once.)
The Two Towers: TT-Xbox\settings.toml.
The Fellowship of the Ring: FOTR-Xbox\settings.toml.
The Third Age: TA-Xbox\settings.toml.

Starting ROTKXbox.exe, TwoTowers.exe, FOTRXbox.exe or TAXbox.exe directly, without the
launcher, uses the same settings.


ROTKFIX.INI SETTINGS
--------------------
The launcher writes ROTKFix.ini in the game folder. You can also edit it in Notepad.

[Graphics]  Screen and picture
  Screen                 Which screen the game uses: main, or DISPLAY2 and so on (default main)
  DisplayMode            borderless, fullscreen or windowed (default borderless)
  Width                  Resolution; 0 = the screen's own (default 0)
  Height                 (default 0)
  RefreshRate            Fullscreen only; 0 = the screen's own (default 0)
  VSync                  1 = no tearing (default 1)
  Renderer               dxvk = Vulkan (recommended), native = Windows' own Direct3D 8 (Wine's under Proton) (default dxvk)
  DxvkFolder             Which DXVK inside the ROTKFix folder draws the game (default dxvk)
  MSAA                   Anti-aliasing: 0, 2, 4 or 8 (default 4)
  AnisotropicFiltering   Texture filtering: 0, 2, 4, 8 or 16 (default 16)
  TextureLODBias         Texture sharpness: 0 = game's own, down to -1.0 = sharpest (default -0.50)
  Sharpening             0-100, 0 = off (also turns off the automatic HUD sharpening). [ switches it on and off while playing (default 60)
  Brightness             Added to the game's own brightness option (0.5-2.0) (default 1.00)
  ColourLook             original, film, vivid or dark. ] switches while playing (default original)
  ColourLookStrength     0-100 (default 100)
  WidescreenFix          1 = see more at the sides instead of a stretched picture (default 1)
  RenderScale            Render resolution: % of the resolution the game is drawn at, then fitted to the screen (50-200; above 100 = supersampling) (default 100)
  HUDEdges               Xbox version: 1 = HUD pieces at the screen edges (with WidescreenFix=1) (default 0)
  SharperText            Xbox version: 1 = text, title and main menu with the PC version's larger fonts and pictures (needs the PC game's Data\Game files here); other menu pictures scaled up sharply (default 0)
  FieldOfView            Percent of the game's own view angle (70-150) (default 100)
  DrawDistance           Percent of the game's own (50-800) (default 100)
  UseGameBrightness      1 = the game's own brightness option works in every display mode

[Frame]  Frame rate
  TargetFPS              Frames per second (the game was made for 60) (default 60)
  Limiter                1 = ROTK Fix's smooth limiter, 0 = the game's own (62 fps, busy CPU) (default 1)
  ShowFPS                1 = a frame rate counter in the corner of the screen (default 0)
  SpinMicroseconds       Fine timing window; leave as it is (default 1000)

[Video]  Movies
  MovieDisplay           auto = cutscenes fill the width, stretch, or 4:3 (default auto)
  SharperMovies          Cutscene sharpening 0-100, 0 = off (default 70)
  CutsceneAudioDelay     Holds the picture back (ms) for Bluetooth sound, 0 = off (default 0)
  AllowSkippingAllVideos 1 = every movie can be skipped (default 1)
  SkipOpeningLogos       1 = go straight to the menus (default 0)

[Sound]  Sound
  Mode                   3D sound and EAX reverb: speakers, headphones, or off (default speakers)

[Gamepad]  Controllers
  Enabled                1 = use modern controllers (as "ROTK Fix Gamepad") (default 1)
  SecondController       1 = a second controller plays player 2 in co-op (default 1)
  ButtonNames            Button pictures in on-screen hints: auto, xbox, playstation, nintendo; original = the game's own text; keyboard = key caps (Xbox version) (default auto)
  HideMousePointer       1 = hide the game's menu pointer while a controller is used (moving the mouse shows it) (default 1)
  Vibration              Rumble strength 0-100, 0 = off (default 100)
  StickDeadzone          Percent (default 12)
  TriggerThreshold       How far a trigger is pulled to count as pressed, percent (default 30)
  HideRealControllers    1 = the game only sees the ROTK Fix controllers (default 1)
  LogInput               1 = log controller details

[GamepadButtons]  Player 1 buttons (A B X Y LB RB LT RT LS RS, by Xbox position)
  SpeedAttack            (default A)
  PhysicalAttack         (default B)
  Parry                  (default X)
  FierceAttack           (default Y)
  JumpBack               (default LB)
  Action                 (default RB)
  Special                (default LS)
  RangedAttack           (default LT)
  KillingMove            (default RT)

[GamepadButtons2]  Player 2 buttons (co-op)
  SpeedAttack            (default A)
  PhysicalAttack         (default B)
  Parry                  (default X)
  FierceAttack           (default Y)
  JumpBack               (default LB)
  Action                 (default RB)
  Special                (default LS)
  RangedAttack           (default LT)
  KillingMove            (default RT)

[Gameplay]  Gameplay
  DamageTaken            Damage you take, % of the game's (10-500) (default 100)
  EnemyDamage            Damage your hits do to enemies, % of the game's (10-500) (default 100)
  UnlockAll              1 = every level and character can be chosen (default 0)
  AllHeroes              Xbox version: 1 = every hero on the character select of a level you've completed (default 0)
  Eowyn                  Xbox version: 1 = Eowyn instead of Faramir (character select, HUD, levels) (default 0)

[Cheats]  Cheats: the game's own secret codes (Xbox version)
  Invulnerable           1 = enemies can't hurt you (default 0)
  InfiniteMissiles       1 = arrows and throwing weapons never run out (default 0)
  AlwaysDevastating      1 = every attack is a devastating one (default 0)
  PerfectMode            1 = the game's Perfect Mode code (default 0)

[Language]  Translation subtitles (Xbox version)
  Subtitles              off, de, fr, es, it, pt, pl, nl, sv, ru: the game's text and spoken lines translated at the bottom of the screen (default off)

[Achievements]  Achievements (both versions; the list is in ROTKFix\\achievements.txt)
  Notify                 1 = a note in the corner when you earn one (default 1)

[Window]  In the background (Xbox version)
  PauseInBackground      1 = the game stops while another window is in front (Alt-Tab) (default 0)
  MuteInBackground       1 = no sound while another window is in front (default 0)
  BackgroundController   0 = controllers only reach the game while its window is in front (default 1)

[Keyboard]  Keyboard and mouse (Xbox version, up to Athelas 1.5: read once into the port's own settings since; on PC the game's own keyboard controls are used)
  Enabled                1 = play with the keyboard and mouse as well as a controller (default 1)
  Player                 Which player the keyboard plays as in co-op: 1 or 2 (default 1)
  MouseAim               1 = while the ranged attack is held, moving the mouse aims (default 1)
  MouseSensitivity       Mouse aiming, % (10-400) (default 100)
  MouseInvertY           1 = mouse aiming up and down reversed (forward aims down) (default 0)
  MouseMenus             1 = in the game's menus the wheel moves up and down and a right click goes back (default 1)
  MoveForward            Keys, comma separated: A-Z, 0-9, F1-F12, Space, Enter, Esc, Tab, Backspace, LShift, LCtrl, LAlt, Up, Down, Left, Right, Numpad0-9, Mouse1-Mouse5 ... (default W)
  MoveBack               (default S)
  MoveLeft               (default A)
  MoveRight              (default D)
  Walk                   Held: move at half speed (default LAlt)
  SpeedAttack            (default Mouse1, Enter)
  PhysicalAttack         Also goes back in menus (default LCtrl, Backspace)
  Parry                  (default Q)
  FierceAttack           (default Mouse2)
  Action                 (default E)
  JumpBack               (default Tab)
  RangedAttack           (default LShift)
  KillingMove            (default Space, Mouse3)
  Pause                  (default Esc)
  Back                   (default Grave)
  Special                (default F5)
  RightStick             (default )
  MenuUp                 (default Up)
  MenuDown               (default Down)
  MenuLeft               (default Left)
  MenuRight              (default Right)

[Textures]  Texture packs
  Dump                   1 = save every texture the game uses as a PNG in ROTKFix\textures\dump (for making texture packs) (default 0)
  Replace                1 = use replacement PNGs from ROTKFix\textures\replace (texture packs) (default 1)

[Extras]  Extras
  DeveloperButtons       1 = show the hidden developer menu buttons (testing) (default 0)

[System]  Windows on ARM (Xbox version)
  OneCore                1 = the game's threads take turns on one processor core, as on the Xbox (try it if the game crashes at random) (default 0)

[Log]  Log (ROTKFix.log)
  Enabled                (default 1)
  Detailed               1 = much more detail, for tracking down a problem (default 0)
  IntervalSeconds        Seconds between frame-rate lines

[Launcher]  Launcher
  Monitor                (default 0)
  CreatedGameSettings    1 = the launcher made the game's ROTK.ini


INCLUDED OPEN-SOURCE SOFTWARE (licences in the licenses folder, and in
ROTKFix\licenses in the game folder once ROTK Fix is set up there)
-----------------------------------------------------------
  DXVK 3.1.1 (zlib)    Vulkan renderer          ROTKFix\dxvk
  SDL3 (zlib)          controllers, launcher    SDL3.dll
  DSOAL, OpenAL Soft (LGPL)  3D sound and reverb  ROTKFix\sound
  Dear ImGui (MIT)     launcher interface
  stb_image, stb_image_write (MIT / public domain)
  Uncial Antiqua, Cinzel, EB Garamond fonts (SIL Open Font License)  launcher
  Cinzel Decorative, IM Fell English fonts (SIL Open Font License)  the Xbox games' in-game menu
  Liberation Sans (SIL Open Font License)  letters in the button pictures
  XboxXBE-Recomp (MIT, (c) 2026 TGP482)  runtime in the four Xbox ports
  PT Sans, Uncial Antiqua, Cormorant Unicase (SIL Open Font License)
                       Polish and Russian text in FOTR-Xbox\fonts
  toml++ (MIT)         settings files in the Xbox ports
  miniz (MIT), LZMA SDK (public domain)  reading update downloads
  Zydis (MIT), glslang (BSD-3-Clause), SPIRV-Tools (Apache 2.0),
  SPIRV-Headers (MIT), Vulkan Memory Allocator (MIT),
  Vulkan headers (Apache 2.0 / MIT),
  SMAA (MIT)           Xbox ports
  Compiler runtimes inside the programs: LLVM libc++, libunwind and
  compiler-rt (Apache 2.0 with LLVM Exceptions), MinGW-w64 runtime (ZPL 2.1),
  GCC libstdc++ and libgcc (GPL 3 with the GCC Runtime Library Exception)
  ROTKPlus mod (MIT)   ROTKFix\mods

UPSCALERS AND FRAME GENERATION (the upscalers folder; licences beside them)
------------------------------------------------------------
  AMD FidelityFX SDK: FSR, FSR frame generation (AMD binary licence)
  NVIDIA Streamline (MIT), NVIDIA DLSS, DLSS frame generation and Reflex
                       (NVIDIA RTX SDKs licence)
  Intel XeSS, XeFG and XeLL (Intel Simplified Software License)
Athelas uses NVIDIA DLSS, AMD FidelityFX Super Resolution and Intel XeSS.
These DLLs belong to NVIDIA, AMD and Intel, ship unmodified and stay under
their own licences, not Athelas' MIT licence: they may not be reverse
engineered or redistributed apart from Athelas. NVIDIA, DLSS, Reflex, AMD,
FidelityFX, Intel and XeSS are trademarks of their owners; Athelas isn't
affiliated with or endorsed by them.

(each Xbox port's own list is THIRD_PARTY.txt in its folder)
ROTK Fix and Athelas are MIT licensed, (c) 2026 Shagg.
