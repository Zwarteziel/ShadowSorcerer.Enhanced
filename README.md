<img width="2560" height="1440" alt="ShadowSorcerer-Enhanced 2026-12-10 17-51-59-87" src="https://github.com/user-attachments/assets/09ae2d26-9642-4262-a449-5dec657b0811" />

# Shadow Sorcerer Enhanced

(Version 1.2.1)

In 1991 SSI and U.S. Gold released [**Shadow Sorcerer**](https://en.wikipedia.org/wiki/Shadow_Sorcerer),
a real-time action role-playing game set in the Dragonlance world of Krynn.
The Companions of the Lance have freed the slaves of Pax Tharkas. Now, they 
have to lead hundreds of refugees across a hostile land, away from the
draconian armies, while four heroes of your choice fight their way through
dungeons, towns and battlefields in an isometric view.

Shadow Sorcerer Enhanced lets you play the MS-DOS version of **Shadow Sorcerer**
on a modern Windows installation without the need to install DOSBox. You need
your own copy of the original game, that can nowadays be bought as part of the
Silver Box Classics bundle on [Steam](https://store.steampowered.com/app/2344020/Silver_Box_Classics/)
or [GOG](https://www.gog.com/en/game/silver_box_classics). The original `SHADOW.COM`,
`INTRO.EXE` and `GAME.EXE` run unchanged inside a small PC emulation layer, while SDL3
handles the window, scaling and sound.

## What's enhanced

_Graphics_
- CRT shaders from DOSBox Staging 0.83 give the picture the look of a VGA monitor of the time
- Window or full screen, with the original 4:3 aspect ratio and *sharp*, *nearest* or *linear* scaling

_Sound_
- Roland MT-32 and CM-32L music, emulated with Munt (you need the ROM files), or a real machine
- Sound effects play on the extra samples of the CM-32L; on an MT-32 they use its drum kit instead
- AdLib music and effects (Nuked-OPL3), and the PC speaker
- (Optional) New music for the map and dungeons. Off by default; Use Extras > New music to switch it on.
- (Optional) The awesome music and sound effects of NancyGold's [excellent version](https://nancygold.itch.io/shadow-sorcerer), from your own copy of its files

_Information_
- A Journal: When the game says "Read Journal Entry 2", the entry follows on screen. `J` opens it.
- A Bestiary and spell list: Select Extras > Bestiary or Extras > Spell list in the game's options menu to see these.
- The refugee council: Extras > Council explains how it decides; after you address it, a panel shows each leader's roll and vote.
- Item information: A panel beneath the item window names the item, says what it does and gives its weight.
- Spell descriptions: A right click on a spell in the Cast or Memorize menu.
- Monster information: A right click on a monster shows information about its hit points and armour class etc.
- Hero values: Hovering over a Companion's name in the Party list shows their abilities, hit points and weapons etc.
- Hex info: On the overland map, a panel describes the terrain and travel time to a tile. (Extras > Hex info).
- Time info: The day and hour when the pointer is on the time bar. Off by default; (Extras > Time info).

_Gameplay_
- Pathfinding: Companions and enemies find their way around walls, pillars and each other.
- Aimed spells: Charm Person, Hold Person, Sleep and Web affect the monster you click, true to AD&D 2e rules.
- Fire Ball: Bursts on the first monster in its path, as in the rules, or optionally on the point you chose. Burn stuff.
- Movement speed: Heroes, monsters and spells in the dungeons, towns and battlefields can move faster or slower.
- The "Ensure NUM LOCK key is on" message at the start is skipped.

_Controls_
- **Keyboard play**: The pointer speeds up while an arrow key is held, Enter and keypad 5 act as the left mouse button and Backspace as the right one. `keyboard=original` gives the 1991 controls back.

_Settings menu_
- Ctrl+M opens a menu in the style of a DOS text screen with nearly all settings, each with a short explanation; the game waits while it is open. With a gamepad: press both sticks in. Its colours are amber; ice blue, green, white and a set of your own, which starts as the journal's parchment, are there too.


##
<img width="2560" height="1440" alt="ShadowSorcerer-Enhanced 2026-12-10 17-56-28-94" src="https://github.com/user-attachments/assets/ae16f6ca-f755-4b61-80a6-d13175b64017" />

## Installation

1. Unzip `ShadowSorcerer-Enhanced-1.2.1.zip` into the top folder of your
   Steam or GOG installation of Shadow Sorcerer, or into the folder that holds
   `SHADOW.COM`, `GAME.EXE` and the `.DAT` files. The program finds the game
   up to four folders below it or three above it; `gamedir=` in the ini file
   sets it by hand.
   
2. For MT-32 or CM-32L music: put the ROM files in the game folder or a folder
   in it (`mt32-roms`, for instance). The ROMs are recognised by their content,
   so the names of the files and folders do not matter. The program looks next
   to itself, in the game folder and the two folders above it, and in DOSBox
   Staging's folder (`%LOCALAPPDATA%\DOSBox`), up to two folders deep; the log
   says which ROMs it found where. Without ROM files the game plays AdLib music.
   
3. _**Optional**_: for the music and sound effects of NancyGold's remake: download
   [her version](https://nancygold.itch.io/shadow-sorcerer) and copy its
   `music` and `sfx` folders into the game folder, for instance as `ng\music` and
   `ng\sfx`. The program looks for them in the game folder and its subfolders, or
   in a folder set with `ng_dir=` in the ini file. 
   With `music=auto` the NG music is used when it is found; `music=ng` asks for
   it explicitly.
   
4. Start `ShadowSorcerer-Enhanced.exe`.

On first start the program writes `shadow-sorcerer-enhanced.ini` next to the
exe. All settings are in that file, each with a short explanation. Most of them
are also in the settings menu (Ctrl+M). Saved games are written to the game folder, as in the original.


## Keys

All keys of the original work (see the manual). Added by Shadow Sorcerer Enhanced:

| Key | Action |
|---|---|
| Ctrl+M | Settings menu; the game waits (gamepad: press both sticks in) |
| Alt+Enter or F11 | Full screen on/off |
| F12 | Screenshot (`shadow-sorcererNNNN.bmp`) |
| Ctrl+F1 | EGA / VGA monitor (saved) |
| Ctrl+F6 | CRT shader on/off (saved) |
| Ctrl+F11 / Ctrl+F12 | Slower / faster emulated PC (saved) |
| Ctrl+F9 | Speed, frame rate and CPU speed in the picture (they are always in the title bar) |
| J | Journal (instead of the game's joystick calibration) |
| Arrow keys, keypad | Move the pointer: slowly at first, faster while held |
| Enter, keypad 5 | Left mouse button (Enter stays Enter while you type a savegame name) |
| Backspace | Right mouse button (stays Backspace while you type) |
| Shift + left click, middle button | On the overland map: the hex or time information in a window |

In the journal: click, Space or Page Down for the next page, Page Up for the
previous page, Left/Right for the other entries, Esc, J or the right mouse
button to close. The game waits meanwhile.

## Changes

- **1.2.1** - A settings menu (Ctrl+M, or both sticks of a gamepad). Movement
  speed, pathfinding, spells, keyboard and panels can be changed while you play.
  The MT-32 and CM-32L ROMs are recognised by their content, wherever they are
  and whatever they are called.
- **1.2.0** - Built on ZWZ.DOS.Enhanced.Core, the shared base of the Enhanced
  DOS games: gamepad support (A/B mouse buttons, right stick pointer, X journal,
  d-pad heroes), the game folder is also found above or below the program
  (GOG / Steam), all settings in one `[game]` section of the ini file (older ini
  files are read). The game plays and sounds as in 1.1.0.
  Extras > Council explains how the refugee council decides, and after you
  address the council a panel shows each leader's roll and vote
  (`council_info=0` in the ini file switches it off).
- **1.1.0** - First public release

## Building from source

The PC emulation (processor, BIOS and DOS, VGA, sound cards, the frontend and
the CRT shaders) is [ZWZ.DOS.Enhanced.Core](https://github.com/Zwarteziel/ZWZ.DOS.Enhanced.Core),
in `core/` (a git subtree). This repository holds the game profile
(`src/game.c`) and the modules for Shadow Sorcerer: the journal, the panels,
movement speed, pathfinding, spells, the keyboard, the sound and the game's own
settings in the settings menu (`src/menu.c`).

The Windows build is cross-compiled on Linux with mingw-w64, a static SDL3 3.4
and a static libmt32emu from [Munt](https://github.com/munt/munt) (built with
CMake and `-Dlibmt32emu_SHARED=OFF`). See `build.sh`, which also builds the
headless test runner:

    ./build.sh            # Windows exe in build/win, test runner build/headless

`build/headless <gamedir> <ms> <script>` runs the game without a window from a
script with key presses, mouse clicks and screenshots (see `core/tools/headless.c`);
`LWAC_SET="music=adlib;new_music=1"` sets the game's settings as in the ini file.
To update the core: `git subtree pull --prefix=core https://github.com/Zwarteziel/ZWZ.DOS.Enhanced.Core main --squash`.

## Thanks

- [Nancy Sadkov](https://aermia.com/), whose [shadow-sorcerer-NG](https://nancygold.itch.io/shadow-sorcerer)
  (a decompilation of `GAME.EXE`, CC0) served as a map of the game's code and
  memory. The item names and descriptions began with the ones she wrote for it.

## Licences

- Shadow Sorcerer Enhanced source code, including the emulation layer:
  GPL-3.0-or-later, (c) 2026 Zwarteziel. See `LICENSE`.
- Munt / libmt32emu (linked statically in the Windows build, emulates the
  MT-32 and CM-32L): LGPL-2.1-or-later, (c) Dean Beeler, Jerome Fisher, Sergey V. Mikayev.
- Nuked-OPL3 (`core/third_party/opl3.c`, `opl3.h`, AdLib music and effects):
  LGPL-2.1-or-later, (c) Nuke.YKT. See `core/third_party/LICENSE.Nuked-OPL3`.
- stb_vorbis (`core/third_party/stb_vorbis.c`, plays the optional NG music):
  public domain / MIT, Sean Barrett.
- CRT shaders and image adjustments (`core/third_party/dosbox-staging-shaders`): MIT,
  (c) The DOSBox Staging Team, Hyllian, Tyrells and others. See the README in
  that folder.
- SDL3 (linked statically in the Windows build): zlib licence.
- Characters of the settings menu and the DOS text screen (`core/pc/text_fonts.inc`): from the Ultimate Oldschool PC Font Pack
  by VileR (https://int10h.org/oldschool-pc-fonts/), CC BY-SA 4.0, changed from outlines to bits.
  See `core/third_party/LICENSE.oldschool-pc-fonts`.
- 8x8 BIOS font: derived from font8x8 by Daniel Hepper (public domain).
- Icon: original pixel art made for this project, GPL-3.0-or-later.
- The journal entries and the spell and monster descriptions are quoted from
  the game's manual, (c) SSI, so that they can be read on screen.
- Shadow Sorcerer and Dragonlance are (c) TSR / SSI / U.S. Gold, now Wizards of
  the Coast. No game files, MT-32 ROMs or shadow-sorcerer-NG music and
  sound files are included.

##
<img width="2560" height="1440" alt="ShadowSorcerer-Enhanced 2026-12-10 17-50-10-35" src="https://github.com/user-attachments/assets/2d727012-ccfa-445f-a2c5-eebb858d72c3" />


