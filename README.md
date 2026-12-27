# SkyRoads Recomp

A native port of **SkyRoads** (1993) and **SkyRoads Xmas Special** by Bluemoon Interactive, for Windows and Linux. The original program is translated from your own copy each time you play.

This is an early version. The original game runs without DOSBox, and roads can be shown in a new widescreen 3D view that is as smooth as your display, with the original's exact handling. The launcher, new soundtrack and other extras come next.

**To play:** put the ZIP of the original freeware SkyRoads or SkyRoads Xmas Special next to the program and start it, or drop the ZIP on its window. None of the game's files or code is in this repository.

| Action | Keyboard | Gamepad (Xbox names) |
|---|---|---|
| Steer, speed up, slow down | Arrow keys | D-pad or left stick |
| Jump | Space | A or right trigger |
| Choose in menus | Enter | A or Start |
| Back in menus | Esc | B |
| Leave a road | Esc | Start |
| Pause | P | Back (View) |
| Leave the game, from the main menu | Esc | Back (View) |
| Next view: classic in 3D (the first time you play), original, chase, cockpit | F5 | Y |
| Wide screen on or off | F6 | |
| CRT look | F7 | |
| Pixels in the 3D views: as large as the original's, half as large, smooth | F8 | |
| Ship in the 3D views: redrawn from more sides, or the original's pictures | F9 | |
| Full screen | F11 or Alt+Enter | |

Progress and `settings.ini` are kept in your user folder. `skyroads GAME SAVE_FOLDER` uses other places.

The 3D view needs a graphics driver with OpenGL 2.1. Without one the game shows the original picture.

## Building

You need CMake, a C compiler (GCC, Clang or MinGW) and Python 3. SDL3 is downloaded if it isn't installed.

    cmake -B build
    cmake --build build

For Windows, from Linux with MinGW installed, add `-DCMAKE_TOOLCHAIN_FILE=cmake-mingw.cmake`. With `-DHEADLESS_ONLY=ON` only the test program is built.

After a change, `python3 tools/check.py build/skyroads-headless GAME` plays the intro and the demo and compares every picture with the version that was checked against DOSBox. How it works is in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Credits and license

SkyRoads is copyrighted by Bluemoon Interactive. This is an unofficial fan project, not affiliated with or endorsed by them. The port's own code is under the [GNU General Public License, version 3](LICENSE); that doesn't cover the original game.

- [SDL3](https://libsdl.org), zlib license
- [TinyCC](https://github.com/TinyCC/tinycc), LGPL 2.1, compiles the game in memory
- [Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3) by Nuke.YKT, LGPL 2.1 or later
- [font8x8](https://github.com/dhepper/font8x8) by Daniel Hepper, public domain
- Notes on the game by [OpenRoads](https://github.com/anprogrammer/OpenRoads) and the ModdingWiki
