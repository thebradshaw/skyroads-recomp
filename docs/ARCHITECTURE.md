# How it works

## Translation
`src/recomp.c` follows every call and jump in the player's SKYROADS.EXE and writes one C function per call target, named `f_<offset>`. `src/compile.c` hands that to TinyCC, which compiles it in memory. Nothing translated is stored or shipped. The scheme comes from [Dig It! Recomp](https://github.com/thebradshaw/dig-it-recomp).

SKYROADS.EXE is a real-mode program with one code segment (image offsets 0000 to 66DF) and one data segment (from 66E0). It is loaded at `LOAD_SEG`. The freeware SkyRoads and the Xmas Special share the same program, byte for byte. The registered 1.0 has another one, which is packed; it isn't supported.

`src/patches.c` lists what can't be found by following calls: functions behind stored pointers, and `changed_constants`, the constants that the program overwrites inside its own instructions. Those are read from memory each time. `patches` puts a line of C in front of an instruction.

## The PC
`src/host.c` stands in for DOS, the BIOS, the timer, the keyboard, VGA mode 13h, and a Sound Blaster at port 220h. `src/audio.c` plays the AdLib and the Sound Blaster. The game's port writes are queued with their time and played 40 ms later, so that the rhythm stays exact.

The timer interrupts 180 times a second. Every fifth one moves the game's clock (DS:160C), so the game runs at **36 steps a second**. The physics take one step per clock step, however fast the picture is drawn.

Waiting loops are patched to sleep (`host_clock`, `host_idle`). Set `SKYROADS_POLLS=1` to have the program name loops that still spin.

## The 3D view
The game keeps running and drawing its own picture. `host_road`, called from patches, copies the road's blocks, colours and backdrop when a road starts, and the ship's place at every step. `src/view3d.c` moves the ship between the last two steps, so it follows the display's rate while the physics stay at 36 steps a second; the picture is up to one step (28 ms) behind.

It draws with OpenGL 2.1, or OpenGL ES 3 on Android, in a context of its own, into a texture that belongs to SDL's renderer. Without OpenGL the program falls back to the original picture. "Road Completed" is cut out of the original's picture (`host_dashboard`).

Lengths across are in the original's pixels at the ship: a block is 46 wide, and 20 or 40 high. Heights are stretched by 1.2, because those pixels weren't square. The original never says how long a block is; `ROW` is a guess that looks right.

The original's road doesn't have a true perspective: it shrinks to nothing after eight rows. At z rows ahead of the ship the scale is (1/(1 + 0.42 z) - 0.2294) / 0.7706, fitted to TREKDAT.LZS, with the horizon on line 32 and the ship's ground on line 102. The classic camera uses the same formula, so its edges fall on the original's.

The look stays close to the original: flat colours, without lights, glows or lines between tiles. The shadow is placed in whole pixels from the ship's own place on the screen, so the two never move against each other. The shadow and the explosion are the original's own pixels, which `host_road` copies from the running game, so none of them are in this repository. The explosion shows a new picture every three steps.

The dashboard of the classic and cockpit views is a model (`src/dash3d.c`): vector shapes at different depths, laid over the original's picture so that every edge falls in the same place. The colours are blended from the player's own copy when a road starts. The dials, displays, lamps and the scanner (which shows the way done) take their colours from the game's screen (`host_shown`), so they always agree with it. The chase view shows its dial alone, see-through, on the right.

In a pipe the ship shows only through the opening behind it (`draw_opening`), and what stands on the rows behind it is drawn over it again, so it vanishes and comes out as in the original. After the end of a road it isn't drawn, also as in the original. When the cockpit's camera is inside the ground or a block, that thing's colour fills the view (`inside_of`).

The ship is a flat picture that faces the viewer. `src/ship.c` draws it from a small model in 390 positions (13 turns, 5 heights of the nose, 3 ways to lean, two views), with whole pixels and the original's few colours; a thread does so the first time that this ship is wanted. With `ship=1` the 3D views show the original's own pictures instead, the very one that the game chose (0E30); the chase camera is then further away, so that they keep their pixels.

By default the view has 400 lines, twice the original's, without smoothing, and the window enlarges it. `pixels` in settings.ini can make it 200 or the window's own. The ship and the explosion are then drawn pixel for pixel.

## The title screen and the level select
On a wide screen `src/title.c` completes the title's road and clouds at both sides. It works with the numbers of the picture's colours, so the sides fade together with it. While the logo slides in, `host_logo` hands over its picture, and the two halves set out from the edges of the wide screen, in the original's half second.

`src/levels.c` makes more of the level select's blue stone from patches of its free areas, each cut to fit its neighbours. `host_levels` hands over the picture before it fades in.

## The launcher
`src/launcher.c`, with `src/ui.c` for text and shapes, comes from [Dig It! Recomp](https://github.com/thebradshaw/dig-it-recomp). It runs in the window's thread and returns the game to play. When the player leaves the game, `play` in `src/platform_sdl.c` returns, and the launcher shows again. The next game starts on a PC that `host_reset` has cleared; the translated program is kept, as both games use the same one. The logos and worlds come from the player's files (`src/pictures.c` unpacks the .LZS pictures), and the road behind them is drawn by `src/backdrop.c`.

`tools/icon.py` draws the icon, a scene like the 3D view, with the ship of `src/ship.c` on a checkered road like the title's; nothing in it comes from the game's files. `res/skyroads.ico` holds it in eight sizes for the Windows program, each drawn with its own pixels; `res/icon.png` (256 pixels) is the window's icon elsewhere.

A ZIP that the player chose, dropped or downloaded is copied to `games` in the save folder. One that lies next to the program is used where it is.

## Android
`android/` is a small Gradle project. It takes SDL's activity from SDL's own package and builds everything else with the same `CMakeLists.txt`, as `libmain.so`. `MainActivity.java` only asks for the display's highest rate, which Android doesn't give to games by itself, and ends the process with the activity.

Android doesn't let an app run files that it wrote, but memory can be made executable, which is all that TinyCC needs here. It compiles for ARM64 and x86-64, so there is no build for 32-bit phones.

`phone` (in `src/platform_sdl.c`) switches to the version for fingers: the launcher draws fewer, larger things (`draw_phone` in `src/launcher.c`), and `src/touch.c` puts controls over the game. In the original's menus a tap presses the keys that lead to what was tapped. When another app comes to the front, a road goes into the game's own pause and the game's thread waits.

To try all that on a computer, set `SKYROADS_PHONE=1`; the mouse is the finger.

## Music
The game draws one of 12 songs whenever a road is chosen from the menu. `host_road_song` draws again if the player switched that one off, and `host_no_song` keeps the game from loading any if all are off. In the launcher `src/music.c` plays the songs itself. Its writes to the AdLib were compared with the game's own for 45 seconds of the intro: they are the same.

## Useful addresses
| DS | |
|---|---|
| 160C | clock, 36 a second |
| AF2C, AF3C | ship's X (8000 = middle) and height (2800 = on the ground) |
| 9628, 962A | ship's distance: fraction, rows |
| 54B8, 9342, 4576 | speeds: forward, up, sideways |
| 933C, 9600, 5488 | input: speed up or down, steer, jump |
| 0BC2 | the song at hand: 0 intro, 1 menus, 2 to 13 roads |
| 933E | road number, 0 to 29 |
| 1638 | the unpacked road, 7 words a row: bits 0-3 colour of the ground, 4-7 of the block's top, 8-11 kind (1 tunnel, 2 low block, 3 with a tunnel, 4 high block, 5 with a tunnel) |
| 41CE | rows in the road |
| 54A0, B14C | fuel and oxygen, 7530 = full |
| 457C, 4578 | what went wrong; steps since the explosion |
| 41D0 | the road's palette |
| 065E | the ship's shadow, 5 masks of 29 x 9 for every 5 pixels of height |
| AF44, AF46 | offset and segment of the ship's pictures: 29 columns of 24 pixels, 2D0 bytes each, 0-13 are the explosion, then 7 places x 3 climbs x 3 flames |
| 0E30 | the picture shown last |
| 517E | segment of the backdrop with the dashboard |

| Code | |
|---|---|
| up to 2AEF | playing a road; 225B waits for the next frame |
| 2D03 | draws the road |
| 3AFB, 3BB0 | timer and keyboard interrupts |

## Testing
`skyroads-headless GAME SAVE_FOLDER [SOUND.raw] < script` plays on a simulated clock; the script format is at the top of `src/platform_headless.c`. `tools/check.py` compares the intro and the demo with a digest.

The digest was taken from a version compared with DOSBox 0.74-3, whose window was filmed for a minute. Its pictures were the same pixel for pixel, except where the film caught a picture half drawn.
