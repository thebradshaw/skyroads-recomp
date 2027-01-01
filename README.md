<h1 align="center">SkyRoads Recomp</h1>

<p align="center">The 1993 DOS classic SkyRoads and its Xmas Special, running natively on Windows, Linux and Android, with optional widescreen 3D views, gamepad support and a launcher.<br>Made by Vibe Slop Studios.</p>

<p align="center">
  <a href="https://github.com/thebradshaw/skyroads-recomp/releases/latest/download/skyroads-recomp-windows-x64.zip"><img alt="Download for Windows" src="https://img.shields.io/badge/Download-Windows%20(x64)-b0148f?style=for-the-badge&logo=windows&logoColor=white" height="44"></a>
  &nbsp;
  <a href="https://github.com/thebradshaw/skyroads-recomp/releases/latest/download/skyroads-recomp-linux-x64.tar.gz"><img alt="Download for Linux" src="https://img.shields.io/badge/Download-Linux%20(x64)-555555?style=for-the-badge&logo=linux&logoColor=white" height="44"></a>
  &nbsp;
  <a href="https://github.com/thebradshaw/skyroads-recomp/releases/latest/download/skyroads-recomp-android.apk"><img alt="Download for Android" src="https://img.shields.io/badge/Download-Android%20(APK)-2e7d4f?style=for-the-badge&logo=android&logoColor=white" height="44"></a>
</p>
<p align="center"><a href="https://github.com/thebradshaw/skyroads-recomp/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/thebradshaw/skyroads-recomp?label=latest%20release&style=flat-square"></a></p>

<p align="center"><img alt="The classic view in widescreen 3D" src="docs/screenshots/classic-3d.png" width="820"></p>

**To play:** download, unpack, and start `SkyRoads.exe` (on Linux, `skyroads`). The launcher finds the ZIPs of the original freeware games next to it or in your Downloads folder. On Android, open the APK to install it ([more](#on-android)).

**You need the original games.** They are not in this repository or its downloads. "Get the games" in the launcher opens [the makers' page](http://www.bluemoon.ee/history/skyroads/) and adds the games once you have downloaded them there. You can also drop a ZIP or folder on the window. Only the freeware versions work; the registered 1.0 isn't supported.

A fan project, not affiliated with or endorsed by Bluemoon Interactive.

| | |
|---|---|
| ![The chase view](docs/screenshots/chase.png) | ![The cockpit view](docs/screenshots/cockpit.png) |
| Chase view | Cockpit view |
| ![The original picture](docs/screenshots/original.png) | ![The CRT look](docs/screenshots/crt.png) |
| The original picture | CRT look |
| ![Xmas Special in the chase view](docs/screenshots/xmas-chase.png) | ![Xmas Special in the classic view](docs/screenshots/xmas-classic.png) |
| Xmas Special, chase view | Xmas Special, classic view |
| ![The launcher's settings](docs/screenshots/launcher.png) | ![The launcher's soundtrack page](docs/screenshots/soundtrack.png) |
| The launcher | The soundtrack page |

<p align="center"><img alt="A road on Android with the touch controls" src="docs/screenshots/android.png" width="820"><br>On Android, with touch controls</p>

<p align="center"><a href="https://buymeacoffee.com/chrisbradshaw"><img alt="Buy me a coffee" src="docs/coffee.svg" width="400"></a></p>

## What it does

- **Runs the real game, without DOSBox.** The original program is translated from your own copy each time you play, so the handling is the original's: its physics still take 36 steps a second.
- **Four views.** Classic redone in 3D, chase, cockpit, or the untouched original picture. The 3D views are drawn at your display's refresh rate.
- **Widescreen.** The roads, the title screen and the level select fill the whole width. The Controls and Help screens keep black bars at the sides.
- **Your choice of look.** The original's ship or one redrawn from more sides, large, small or no pixels, four dashboard layouts and a CRT look.
- **Keyboard and gamepad.** Every key and button can be changed.
- **The soundtrack.** Listen to the original music and choose which of the 12 road tracks may play.
- **Touch controls** on Android.
- **A launcher** for both games, with all the settings in one place.

## Playing

| Action | Keyboard | Gamepad (Xbox names) |
|---|---|---|
| Steer, speed up, slow down | Arrow keys | D-pad or left stick |
| Jump | Space | A or right trigger |
| Choose in menus | Enter | A or Start |
| Back in menus | Esc | B |
| Leave a road | Esc | Start |
| Pause | P | Back (View) |
| Back to the launcher, from the main menu | Esc | Back (View) |
| Next view: classic in 3D (the first time you play), original, chase, cockpit | F5 | Y |
| Dashboard in the 3D views: automatic, full, only the dial, none | F4 | |
| Wide screen on or off | F6 | |
| CRT look | F7 | |
| Pixels in the 3D views: as large as the original's, half as large, smooth | F8 | |
| Ship in the 3D views: redrawn from more sides, or the original's pictures | F9 | |
| Full screen | F11 or Alt+Enter | |

Progress and `settings.ini` are kept in your user folder. `skyroads GAME SAVE_FOLDER` uses other places and starts the game without the launcher.

The 3D view needs a graphics driver with OpenGL 2.1. Without one the game shows the original picture.

### On Android

The app isn't in an app store, so Android asks you to allow the installation. It needs Android 7 or newer on a 64-bit phone or tablet with OpenGL ES 3. It contains no game files: "Get the games" opens the makers' page, and "Choose the ZIPs" adds what you downloaded there.

On a road, steer with your left thumb (up is faster, down is slower) and tap the right half of the screen to jump. Buttons at the top leave the road, change the view and pause. In the game's own menus, tap what you want; on the list of roads, the first tap chooses a road and the second starts it. The launcher's Controls page has three sizes for the controls. Gamepads work too, and hide the touch controls.

## Building

You need CMake, a C compiler (GCC, Clang or MinGW) and Python 3. SDL3 is downloaded if it isn't installed.

    cmake -B build
    cmake --build build

For Windows, from Linux with MinGW installed, add `-DCMAKE_TOOLCHAIN_FILE=cmake-mingw.cmake`. With `-DHEADLESS_ONLY=ON` only the test program is built.

For Android you need its SDK and NDK 28.2, and Gradle 9. `gradle -p android assembleRelease` makes `android/app/build/outputs/apk/release/app-release.apk`. It is signed with your own debug key, unless `SKYROADS_KEYSTORE` and `SKYROADS_KEYSTORE_PASSWORD` name another (alias `skyroads`).

After a change, `python3 tools/check.py build/skyroads-headless GAME` plays the intro and the demo and compares every picture with the version that was checked against DOSBox. How it works is in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Credits and license

SkyRoads is copyrighted by Bluemoon Interactive. This is an unofficial fan project, not affiliated with or endorsed by them. The port's own code is under the [GNU General Public License, version 3](LICENSE); that doesn't cover the original game, or the pictures in `docs/screenshots`, which show its artwork and stay the property of its owners. They are included only to show what the port does.

- [SDL3](https://libsdl.org), zlib license
- [TinyCC](https://github.com/TinyCC/tinycc), LGPL 2.1, compiles the game in memory
- [Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3) by Nuke.YKT, LGPL 2.1 or later
- [stb_truetype](https://github.com/nothings/stb) by Sean Barrett, public domain
- [Nunito](https://github.com/googlefonts/nunito) and [Russo One](https://fonts.google.com/specimen/Russo+One), the launcher's typefaces, SIL Open Font License
- [font8x8](https://github.com/dhepper/font8x8) by Daniel Hepper, public domain
- Notes on the game by [OpenRoads](https://github.com/anprogrammer/OpenRoads) and the ModdingWiki
