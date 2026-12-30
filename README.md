# KIRA PROJECT - HIKARI STUDIOS

## Silent Hill 2 DS port converter

A small Mac app that turns **your own installed copy** of *Silent Hill 2: Director's Cut* for PC into a game for the **Nintendo DS**.

You choose the folder of the game, press **Make DS rom**, and get one file: `Silent Hill 2.nds`.

> **There is no game in here.** The app and this repository hold programs only: no models, pictures, music, voices, films or ready-made DS file.
> Everything of the game is read from your copy, on your Mac. Without it the app can do nothing.
>
> This is an unofficial, free fan project. It is not connected with, or approved by, Konami or Nintendo.

![The app](docs/app.png)

## What you need

| | |
|---|---|
| Mac | Intel processor, macOS 12 Monterey or newer. (Apple silicon: should run with Rosetta 2, not tested.) |
| Free space | 6 GB on the disk of your home folder, and 500 MB for the finished game |
| Memory | 8 GB |
| Time | **Leave it on overnight.** Measured: about 2 and a half hours on a 12-core Mac Pro. Our estimate for a 2-core MacBook Pro of 2015: 6 to 8 hours. You can stop and go on later. |
| The game | *Silent Hill 2: Director's Cut* for PC, installed (see below) |
| To play | A DS, DS Lite, DSi or 3DS with a flash card or homebrew loader, or an emulator (melonDS, DeSmuME) |

## How to get the PC game

The DS version is made from the **original PC game of 2002**. As far as we could find (December 2026), it is **not sold as a download** any more. You need a used copy on disc:

1. Look for **"Silent Hill 2 Director's Cut PC"** on eBay, or in shops for used games. It is a PC game by Konami on CD-ROM. Some listings call it *Restless Dreams*.
2. Check with the seller that it is the **PC** version, not PlayStation 2 or Xbox, that all discs are there, and that the box or disc says **Director's Cut**. The app checks for that edition. The first PC release (versions 1.0 and 1.1) has other files and is refused.
3. **Do not buy the *Silent Hill 2* on Steam, GOG or Epic for this.** That is the remake of 2024, a different game. Its files do not work here.

Please do not ask here for the game, for its files or for a ready DS file. Such requests are closed.

## Step by step

### 1. Install the game
The game installs on Windows. Use a Windows PC, or Windows in a virtual machine on your Mac. Choose the full installation.

### 2. Bring the folder to your Mac
Copy the whole installed folder with a USB stick or over the network. It holds `sh2pc.exe` and a folder `data` (about 2.3 GB). It should look like this:

```
Silent Hill 2/
  sh2pc.exe
  data/
    bg/  bg2/  chr/  chr2/  demo/  demo2/  etc/  menu/  movie/  pic/  sound/
```

Use an untouched installation. Extra files do no harm, but the app stops when one of the game's own files is missing or was replaced (packs with new textures, films or sound do that) and tells you which.

### 3. Get the app
Download `KIRA-PROJECTS-1.0.3.zip` from [Releases](https://github.com/hikari1965/KIRA-PROJECTS/releases), open it and move **KIRA PROJECTS** to your Applications folder.

The app has no paid Apple signature, so macOS stops it the first time: **right-click the app, choose Open, then Open again**. On newer versions of macOS: System Settings > Privacy & Security > Open Anyway.

### 4. Make the DS game
1. Press **Choose game folder…** and pick the folder from step 2. The app checks it. The cartridge then gets its label, made from your copy.
2. Press **Make DS rom** and choose where `Silent Hill 2.nds` goes.
3. Leave the Mac on its charger with the **lid open**. The app keeps it awake, and shows what it is doing.

You may press **Stop** or quit at any time. Finished parts are kept, and the next start goes on from there.

### 5. Play
Copy `Silent Hill 2.nds` to the card of your flash card or console, together with your other DS games, and start it. In TWiLight Menu++ it appears as:

> **Silent Hill 2 - Konami**
> HIKARI studios

If it stops on two white screens, start it through [nds-bootstrap](https://github.com/DS-Homebrew/nds-bootstrap) (TWiLight Menu++ does) or choose "homebrew mode" in your card's menu.

| Button | |
|---|---|
| D-pad | walk and turn |
| B | run |
| A | look, take, open |
| hold L, then A | aim, strike or shoot |
| R | camera behind James, or back to the original camera |
| Y | flashlight |
| X | items |
| START | pause |
| Touch the map | larger map |

**Keep the DS file to yourself.** It is made of the game you bought. Do not upload or share it.

## How well does it work?

It is a conversion for a console with 4 MB of memory: 20 pictures a second, reduced models and small textures.
- Tested on a DS and a DSi **in an accurate emulator** (melonDS): the opening from the first room to the cemetery gate, the story from there to an ending, 830 walks through the rooms, and 115 staged scenes. For 1.0.3 the opening (DS and DSi) was tested in the file the app makes, and the cube with the app's data and a test build of the DS program; the story, the walks, the scenes and a minute of each of the nine boss fights (played by a script, not to their end) ran on a build of our own with the same changes. 798 of the walks reach their goal; most of the others are cut short by a scene, a monster or a locked door.
- The converted game that this app makes has **not yet been played on a real console**. Earlier builds of the same DS program and the same conversion have, on a DS with a flash card and on a DSi.
- The app was tested on macOS 12 with one copy of the game (the English Director's Cut). Other macOS versions and other language editions are not tested.
- Known: some far figures are very simple; a few rooms show small gaps in walls; the DS shows less detail than the PC in every room.
- Faults you find: please open an issue with the place in the game, your console, your card, and `KIRA_LOG.txt` from the card.

## Changes

**1.0.3** (30 December 2026)
- The cube of the labyrinth has a screen of its own: the cube is seen from close by on the upper screen and turns slowly, the buttons are on the touch screen (the D-pad works too). Before, there were only two numbers. The six faces keep their eye colours.
- Monsters are solid: James can no longer walk through them.
- Pyramid Head could lose his skin in a crowded picture and stay smooth and grey for the rest of the fight. He keeps it.
- A staged scene waits until its figures and its room are read from the card. With a slow card the first shots could be missing.
- The lift of the labyrinth: its gate opens and stays open as in the original, and the two leaves no longer cross each other.
- If something writes over the pictures of a figure, the game puts them back and notes it in `KIRA_LOG.txt`.
- A piece of a room that found no memory for the flashlight for a moment stayed without its own light until the room was left. It asks again later now.
- Not solved for certain: on a real DSi Pyramid Head's pictures were seen damaged during the fight on the stairs. We could not make it happen in the emulator. If you see it, please send us `KIRA_LOG.txt`.

**1.0.2** (29 December 2026)
- Objects no longer stay away when memory is short. The body with the apartment gate key could be missing after a longer play, and other objects in the town, the apartments and the hospital too.
- The camera is closer to James: 60 % closer than the original, 45 % before. Staged scenes keep the original camera.
- Out of doors the camera looks down after James when he would run out of the picture.

**1.0.1** (29 December 2026)
- The meeting with Angela in the cemetery can no longer be walked past. It starts from the same six areas as in the original.
- The lower screen shows the town map in the opening, once James has it.
- The build scripts can be started as this page says.

A DS file made with an older version stays as it is. To get the changes, make it again with the new app.

## Where everything comes from

| In the DS game | Read from your copy |
|---|---|
| Rooms, their light, walls and cameras | `data/bg`, `data/bg2` |
| People, monsters, weapons, their movements | `data/chr`, `data/chr2` |
| Staged scenes | `data/demo`, `data/demo2` |
| Films | `data/movie` |
| Music, sounds, voices | `data/sound` |
| Pictures, menus, maps, objects | `data/pic`, `data/menu`, `data/chr/item`, `data/etc` |
| Texts | `data/etc/message` |
| Doors, events, places of objects and monsters | tables in `sh2pc.exe` |
| Picture on the label | one image of a film in `data/movie` |

Not from your copy: the program that runs on the DS (written for this project, `engine/`), the short HIKARI studios opening (drawn by the converter), and the letters, which are drawn on your Mac with its own Georgia font.
`tests/audit.py` looks for files that should not be here. `tests/leakcheck.py` compares every file of this project with every byte of an installed copy.

## Build it yourself

You need the Xcode Command Line Tools, [BlocksDS](https://blocksds.skylyrac.net/docs/) 2.0.2 and a Python 3.12 with NumPy and Pillow.

```sh
git clone https://github.com/hikari1965/KIRA-PROJECTS && cd KIRA-PROJECTS
builder/build_native.sh                                       # small C helpers
BLOCKSDS_ENV=/path/to/blocksds-env.sh engine/build_engine.sh  # the DS program; the file sets BLOCKSDS and the paths

# without the app (needs ffmpeg and ffprobe; use 9.1: one older build made the films three times larger, too large for a DS file)
python3 builder/make_rom.py --game "/path/to/Silent Hill 2" --work work --out "Silent Hill 2.nds" --ffmpeg /path/to/ffmpeg

# the app: a conda-forge environment (python=3.12 numpy pillow) and a folder with static ffmpeg and ffprobe (9.1, configured with
# --disable-autodetect --enable-zlib --disable-network --enable-static --disable-shared, built with nasm)
app/build_app.sh /path/to/python-env /path/to/ffmpeg-folder dist
```

Run `make_rom.py` with `--check` to only check a copy.

## Problems

| You see | Do this |
|---|---|
| "This is not the game folder" | Choose the folder that holds `sh2pc.exe` and `data`, not the folder above it, and not the CD |
| "Not the Director's Cut", or a list of changed files | Install the game again from the discs, without mods, and copy the folder again |
| Not enough space | Free some space, or use the command line with `--work` on another disk |
| A part failed | Press **Make DS rom** again: only the missing parts are made. If it fails again, open an issue with the name of the part |
| The rom does not start on the card | Copy it again and compare the size. Try nds-bootstrap |

## Credits and licence

GPL-3.0-or-later, see [LICENSE](LICENSE). Who did what: [CREDITS.md](CREDITS.md).
This project leans on [sh23ds](https://github.com/ankushKun/sh23ds) by ankushKun, the open-source 3DS port, which reads the game's tables. Thank you.

It was written by hikari1965 with an AI assistant (Claude). It was directed, played and corrected by a person on real consoles.

*Silent Hill* is a trademark of Konami Digital Entertainment. Nintendo DS is a trademark of Nintendo. Support the people who made the game: buy it.
