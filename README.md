# SkyRoads Recomp

A native port of **SkyRoads** (1993) and **SkyRoads Xmas Special** by Bluemoon Interactive, for Windows and Linux. The original program is translated from your own copy each time you play.

This is an early version: the original game, picture and sound, running without DOSBox. The new 3D view, launcher, soundtrack and other extras come next.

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
| CRT look | F7 | |
| Full screen | F11 or Alt+Enter | |

Progress and `settings.ini` are kept in your user folder. `skyroads GAME SAVE_FOLDER` uses other places.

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
