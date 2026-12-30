# Credits

*Silent Hill 2* was made by Team Silent and Konami. Nothing of it is in this repository.

| Work | By | Licence |
|---|---|---|
| `builder/sh2conv/`: tables, events, rooms, texts and scene data read from the PC game; the list of files of the Director's Cut; some of the game logic in `engine/kira/` | [sh23ds](https://github.com/ankushKun/sh23ds), ankushKun (commit 986917f, changed here; the lift of the labyrinth after commit 40591e5; the look of the touch buttons and the rule how people and monsters push each other after its `touchui.c` and `enemy.c`) | GPL-3.0 |
| Fixes and research on the PC program that sh23ds builds on | [Silent Hill 2: Enhanced Edition](https://github.com/elishacloud/Silent-Hill-2-Enhancements), Elisha Riedlinger and contributors | |
| Notes on the file formats (no code copied) | [SilentHillDatabase](https://github.com/Polymega/SilentHillDatabase) by Polymega and contributors, [SH2_map](https://github.com/alanm20/SH2_map) by alanm20 | |
| DS toolchain, libnds, maxmod, ndstool | [BlocksDS](https://github.com/blocksds/sdk) and its authors | Zlib, MIT, GPL-3.0 and others |
| DS hardware notes | GBATEK by Martin Korth | |
| Films and sound decoding in the app | [FFmpeg](https://ffmpeg.org) 9.1 | LGPL-2.1-or-later |
| Python, NumPy, Pillow, OpenBLAS | their authors, built by [conda-forge](https://conda-forge.org) | see `app/licences/` |
| Polygon reduction | after Garland and Heckbert, "Surface Simplification Using Quadric Error Metrics", 1997 | |
| Converter, DS engine, app | hikari1965 (HIKARI studios), written with an AI assistant (Claude) | GPL-3.0-or-later |

Tested with melonDS and DeSmuME, and on real consoles.
