# ProsperoArcade

An **unofficial** port of [MAME](https://www.mamedev.org) 0.289 to jailbroken PlayStation 5 consoles, as a native app.

It is written from scratch as a new system layer (`src/osd/ps5`) on top of unmodified upstream MAME: no SDL and no other
port underneath. Video, sound and controllers use the console's own libraries, and MAME's recompilers produce native
code when the jailbreak allows it.

- every system of MAME 0.289
- its own game list, with filters, search, pictures and descriptions
- 4K output, with a choice of scalers for the game's picture
- an arcade monitor's look (scan lines, phosphors, round corners, curved glass) and a bezel for every game
- a [pause menu](#the-pause-menu) to change game without closing the app
- native recompilers (JIT) for the heavy machines, such as Killer Instinct
- up to four DualSense controllers, one for each signed-in user
- an on-screen keyboard inside MAME's menus, and the interface in the console's language

> This project is not made, endorsed or supported by the MAME team or by Sony. **No games, ROMs, BIOS files or CHDs are
> included, and none can be downloaded with it.** Use only software you have the right to use.
> MAME® is a registered trademark of Gregory Ember.

Several emulators on the same console? [ProsperoFront](../../../ProsperoFront) puts them all in one place.

## Contents

- [Requirements](#requirements)
- [Installation](#installation)
- [Adding games](#adding-games)
- [Controls](#controls)
- [Game list](#game-list)
- [4K and picture settings](#4k-and-picture-settings)
- [Settings](#settings)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [Known limits](#known-limits)
- [Licence and credits](#licence-and-credits)

## Requirements

- A jailbroken PS5 that can start homebrew apps (title folders). Developed and tested on **firmware 11.40** with
  [OnionHEN](https://github.com/aydencharles/onionHEN). Other firmwares and jailbreaks may work but are untested.
- About 700 MB free on the internal storage or on a USB drive.
- Your own ROM sets in the format of **MAME 0.289**.

## Installation

1. Download `ProsperoArcade-v1.2.0.zip` from the [Releases](../../releases) page and unpack it. You get a folder named
   `PPSA99289`.
2. Copy the whole folder to where your jailbreak looks for apps, for example `/data/homebrew/PPSA99289`. FTP or a USB
   drive are both fine.
3. Allow the app to leave its sandbox. **MAME needs this to read your ROM folders and to run at full speed.** With
   OnionHEN, add the title to the list in `/data/OnionHEN/config.ini`:

   ```ini
   [app_jailbreak]
   exact_title_ids=ITEM00001,NPXS39041,PKGI13337,PKGI12345,TOOL00001,PPSA99289
   ```

   Keep the titles that are already in that line and add this one after a comma. etaHEN understands the same request.
4. Start the jailbreak, let it mount the app (ShadowMountPlus or your usual tool) and open **ProsperoArcade** from the
   home screen.

To update, replace the `PPSA99289` folder. Settings and saves are in MAME's home folder, not in the app. If you put ROMs
in `PPSA99289/roms`, move them out first.

## Adding games

Copy the ROM sets as `.zip` files, **without unpacking or renaming them** (`pacman.zip`, `sf2.zip`...). These folders are
searched, in this order:

| Folder | Note |
| --- | --- |
| `<home>/roms` | MAME's home folder, see below |
| `/data/roms` | internal storage |
| `/mnt/usb0/roms` ... `/mnt/usb8/roms` | USB drives, folder `roms` |
| `PPSA99289/roms` | inside the app itself |

MAME's **home folder** is the first of these that exists; if there is none, `/data/mame` is created:

`/mnt/usb0/mame` ... `/mnt/usb3/mame`, `/mnt/ext0/mame`, `/mnt/ext1/mame`, `/data/mame`

It also holds `cfg/`, `nvram/`, the saved states, `mame.ini` and the log `mame.log`.

Games with a hard disk or a CD need the `.chd` file too, in a folder with the name of the game:

```
roms/kinst.zip
roms/kinst/kinst.chd
```

Some games also need the BIOS set of their system (for example `neogeo.zip`) in the same folder.

## Controls

### In the game list

| Button | Action |
| --- | --- |
| D-pad up/down, left stick | move |
| Cross | start the game |
| Left | open the filters |
| Right | open the video settings |
| Triangle | search by title or ROM name |
| Square | next picture |
| L1 / R1 | previous / next page |
| L2 / R2 | previous / next letter |
| OPTIONS | MAME's own menu, with all its settings |
| Circle | clear the search, or quit |

### In a game

| Button | Action |
| --- | --- |
| Left stick, D-pad | joystick |
| Cross, Circle, Square, Triangle, L1, R1, L3, R3 | buttons 1 to 8 |
| L2 / R2 | analogue pedals |
| **Touchpad click** | insert a coin |
| **OPTIONS** | start |
| **L3 + R3** | open or close MAME's menu |
| **OPTIONS + touchpad click** | pause, with a menu: see below |

### The pause menu

**OPTIONS + touchpad click** stops the game and opens a menu beside it:

- **Continue**: Circle does the same
- **Change game**: opens the game list without closing the app, even when the game was started from ProsperoFront
- **Picture**: the settings [below](#4k-and-picture-settings), changed with left and right while the game's picture shows
  the result
- **Back to ProsperoFront**, or **Quit ProsperoArcade** when it was not started from there

Changing game or leaving ends the one that is running. To go on from the same point another time, save it first in MAME's
menu, for the games that can.

### In MAME's menus

| Button | Action |
| --- | --- |
| Cross / Circle | confirm / back |
| Square / Triangle | clear / help |
| L2 + R2 | on-screen keyboard; Cross types, Square deletes, Triangle is a space, R1 is shift, Circle closes it |

All of them can be changed in MAME's menu, under the input settings.

## Game list

At first the list shows the games you have a ROM set for. The filters (press **left**) add up: available or not, type
(arcade, console, handheld...), system, maker, year, working or not, originals or clones, orientation, CHD, save states.

"Available" means that a file or folder with the name of the game is there: its contents are not checked. A clone stored
inside the set of its parent (a *merged* set) is listed as not available, but it still starts.

Pictures come from the first of these that has them:

1. the `snap/`, `titles/`, `marquees/`, `cabinets/` and `flyers/` folders in the home folder (`kinst.png`)
2. the ones downloaded before, in `frontend/<rom>/` in the home folder
3. [ArcadeDB](https://adb.arcadeitalia.net), by ROM name, only for the selected game

Only the name of the selected game's ROM set is sent. `ps5_artwork 0` turns downloads off.

## 4K and picture settings

Press **right** in the game list. Inside a game the same settings are in the pause menu, and in MAME's (**L3 + R3**), under *Slider
Controls*, where you see the difference at once. [ProsperoFront](../../../ProsperoFront) has them too: press **right** in
its list of arcade games.

| Setting | Choices | |
| --- | --- | --- |
| Resolution | **4K**, 1080p | what everything is drawn at: game, artwork, menus and game list |
| Game picture | **Sharp** | square pixels, all of the same size |
| | Smooth | blends the pixels into each other (bicubic) |
| | Rounded | rounds the stairs on the outlines (Scale2x), then blends; for games drawn by hand |
| Arcade screen | **Off** | the picture as it is, with square corners |
| | Flat CRT | a cabinet's monitor: scan lines, coloured phosphors and round corners |
| | Curved CRT | the same on bent glass, a little darker towards the corners |
| Bezel | **Off**, On | the monitor's frame around a slightly smaller picture |

- The games themselves keep their original resolution, usually about 320 x 240: this is upscaling, not a re-rendering
  with more detail. Vector games, artwork and text do gain detail.
- If drawing in 4K slows a game down, that game goes on at 1080p and a message says so.
- If the console does not grant a 4K display, the app uses 1080p.
- If you start the app at 1080p and then choose 4K, it takes effect the next time you open the app.
- No picture at all? Put `ps5_resolution 1080p` in `mame.ini`.
- *Arcade screen* works together with *Game picture*. On a monitor that stands on its side the scan lines are upright, as
  in the cabinet. It leaves games with an LCD and vector games as they are.

### Bezels

With *Bezel* on, the first of these that exists is shown:

1. MAME's own artwork, in the `artwork/` folder of the home folder (`kinst.zip`), when it has a bezel
2. your picture: `bezels/kinst.png` in the home folder, a PNG with a see-through window in the middle, usually
   1920 x 1080. The game goes in the window. A clone without one uses that of the original game (`kinst.png` for `kinst13`)
3. one made on the spot: a monitor's frame, with the game's flyer and cabinet beside it. They are the pictures of the
   game list; the ones that are missing are downloaded from ArcadeDB the first time, unless `ps5_artwork` is 0

No bezels or pictures of games come with ProsperoArcade.

## Settings

MAME's settings are all in its own menu, and are kept in `mame.ini` in the home folder. These exist only here:

| Option | Default | |
| --- | --- | --- |
| `ps5_frontend` | 1 | 0 starts with MAME's original menu |
| `ps5_artwork` | 1 | 0 downloads no pictures |
| `ps5_resolution` | 4k | `4k` or `1080p` |
| `ps5_filter` | sharp | `sharp`, `smooth` or `rounded` |
| `ps5_tube` | off | the arcade screen: `off`, `flat` or `curved` |
| `ps5_bezel` | 0 | 1 shows a bezel |
| `drc_use_c` | 0 if the JIT works | 1 uses the slower portable recompiler |
| `language` | the console's | name of a folder in `PPSA99289/language`, for example `Italian` |

## Troubleshooting

**The game list is empty.** The app is probably still in its sandbox and cannot see your folders: check step 3 of the
installation. Then check that the files are `.zip` and are in one of the folders above.

**A game does not start.** The list shows MAME's own reason, usually missing files. The set must match MAME 0.289; sets
made for other versions often lack some files. Use a ROM manager to rebuild them.

**Heavy games are slow.** Look for `JIT` in `mame.log`. "JIT available" is what you want; otherwise the jailbreak did not
answer (step 3 again). If a file named `nojit` is in the home folder, delete it.

**No pictures.** The console needs an internet connection and the right date and time.

**Anything else.** Attach `mame.log` when you open an issue here. Please **do not report problems to MAMEdev**: they do
not support this port.

## Building from source

Linux is needed; WSL works. On Debian or Ubuntu:

```bash
sudo apt-get install clang-18 lld-18 llvm-18 make python3 git wget unzip zlib1g-dev
git clone https://github.com/SlopRviju/ProsperoArcade.git
cd ProsperoArcade
bash tools/build.sh
```

The script downloads the SDK, MAME and Mbed TLS at fixed versions, adds the PS5 layer, applies the patches, compiles and
leaves the finished app in `dist/PPSA99289`. Everything is kept in `~/ps5`. The first full build takes several hours and
about 1.2 GB of memory for each parallel job; if it stops, run it again and it goes on from there.

| Command | Result |
| --- | --- |
| `bash tools/build.sh` | every system |
| `QUICK=1 bash tools/build.sh` | only the drivers in `drivers/default.txt`, to try the tools |
| `SOURCES=src/mame/rare/kinst.cpp bash tools/build.sh` | only the drivers you name (comma-separated) |
| `JOBS=4 bash tools/build.sh` | four parallel jobs |
| `INSTALL_DIR=/mnt/d/homebrew bash tools/build.sh` | also copies the app there, keeping the ROMs in it |
| `PAYLOAD=1 bash tools/build.sh` | also makes an ELF payload; `tools/deploy.py <address>` sends it |

<details>
<summary>What is where</summary>

| Path | |
| --- | --- |
| `src/osd/ps5/ps5main.cpp` | start-up, options, home folder, request to the jailbreak, JIT check |
| `src/osd/ps5/ps5video.*`, `ps5display.*` | picture: settings, frames, the console's display buffers |
| `src/osd/ps5/ps5raster.*`, `ps5pool.h` | drawing, scaling and the arcade screen, on several threads |
| `src/osd/ps5/ps5bezel.*`, `ps5tube.h` | bezels, and the shape of the screen's glass |
| `src/osd/ps5/ps5sound.cpp`, `ps5input.cpp` | sound and controllers |
| `src/osd/ps5/ps5lib.cpp` | memory and JIT |
| `src/osd/ps5/ps5front.*`, `ps5ui.*`, `ps5draw.*`, `ps5catalog.*` | game list |
| `src/osd/ps5/ps5art.*`, `ps5net.cpp` | pictures, HTTPS client |
| `src/osd/ps5/ps5text.*` | on-screen keyboard |
| `src/osd/ps5/ps5pause.*` | pause menu |
| `scripts/src/osd/` | build rules for MAME's build system |
| `patches/`, `tools/patch_mame.py` | changes to MAME's own files |
| `tools/make_title.sh`, `tools/title/` | packaging as an app |
| `tools/make_art.py` | icon and background |
| `tools/preview/` | draws the game list, and checks the scalers, the arcade screen and the bezels, on a PC |

</details>

## Known limits

- The picture is drawn by the processor; there is no GPU renderer, so no shaders (BGFX, HLSL).
- No USB keyboard or mouse, no emulated network, no MIDI.
- Japanese, Korean, Chinese, Arabic and Thai consoles get the interface in English.
- Whether a machine works, and how well, depends on MAME's own emulation of it. Not every system has been tried on a PS5.

## Licence and credits

**The emulator is MAME, and it is the work of MAMEdev and its contributors.** This project only adds what MAME needs to
run on a PS5. It also stands on the code of the people below; thank you all.

### Code in the app

| Project | By | Used for | Licence |
| --- | --- | --- | --- |
| [MAME](https://github.com/mamedev/mame) 0.289 | [MAMEdev and contributors](https://www.mamedev.org) | the emulator: every machine, the menus, the recompilers | GPL-2.0-or-later, most files BSD-3-Clause |
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) | John Törnblom and contributors | compiler set-up, C and C++ libraries, system library stubs | GPL-3.0-or-later |
| [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) | Mihawk-99 | converter from ELF to a PS5 module, signer, `libc.prx` generator | GPL-3.0-or-later |
| ps5-native-app-boilerplate, in PS5_Vulkan | BlackBearReloaded | the basis of the native app tooling | GPL-3.0-or-later |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | the Mbed TLS contributors | HTTPS | Apache-2.0 or GPL-2.0-or-later |
| [LLVM](https://llvm.org) libc++, libc++abi, libunwind | the LLVM project | C++ library | Apache-2.0 with LLVM exception |
| [stb_image, stb_truetype](https://github.com/nothings/stb) | Sean Barrett | pictures and fonts in the game list | MIT or public domain |
| [RapidJSON](https://rapidjson.org) | Tencent and Milo Yip | JSON | MIT |
| [asmjit](https://asmjit.com) | Petr Kobalicek and the AsmJit authors | MAME's native recompilers | zlib |
| [Roboto](https://github.com/googlefonts/roboto) | Google | font | Apache-2.0 |

MAME brings more libraries with it (SQLite, Lua, FLAC, zlib, Zstandard, expat, pugixml, ymfm and others): they are all in
[THIRD_PARTY.md](THIRD_PARTY.md), with versions, licences and the changes made to MAME.

### Knowledge and services

- [Scale2x](https://www.scale2x.it) by Andrea Mazzoleni: the algorithm of the *Rounded* picture, written anew here
- MAME's software renderer by Aaron Giles: the drawing of lines, artwork and menus follows it (BSD-3-Clause)
- [OnionHEN](https://github.com/aydencharles/onionHEN) by aydencharles, and etaHEN by LightningMods and contributors: the
  jailbreak-on-demand request this app makes at start
- [ArcadeDB](https://adb.arcadeitalia.net) by Motoschifo: pictures and descriptions of the games
- the PS5 homebrew scene, for the research all of this rests on

### Licence

MAME as a whole is GPL-2.0-or-later. The PS5 layer is BSD-3-Clause, like most of MAME. The compiled app also contains
GPL-3.0-or-later code, so **the released builds are under [GPL-3.0-or-later](LICENSE)**. The licences of all the parts are in
the `licenses/` folder of every build. There is no warranty.

Is your work here without your name, or with the wrong licence? Please open an issue and it will be corrected.
