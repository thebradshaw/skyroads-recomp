# How it works

## Translation
`src/recomp.c` follows every call and jump in the player's SKYROADS.EXE and writes one C function per call target, named `f_<offset>`. `src/compile.c` hands that to TinyCC, which compiles it in memory. Nothing translated is stored or shipped. The scheme comes from [Dig It! Recomp](https://github.com/thebradshaw/dig-it-recomp).

SKYROADS.EXE is a real-mode program with one code segment (image offsets 0000 to 66DF) and one data segment (from 66E0). It is loaded at `LOAD_SEG`. The freeware SkyRoads and the Xmas Special share the same program, byte for byte. The registered 1.0 has another one, which is packed; it isn't supported.

`src/patches.c` lists what can't be found by following calls: functions behind stored pointers, and `changed_constants`, the constants that the program overwrites inside its own instructions. Those are read from memory each time. `patches` puts a line of C in front of an instruction.

## The PC
`src/host.c` stands in for DOS, the BIOS, the timer, the keyboard, VGA mode 13h, and a Sound Blaster at port 220h. `src/audio.c` plays the AdLib and the Sound Blaster. The game's port writes are queued with their time and played 40 ms later, so that the rhythm stays exact.

The timer interrupts 180 times a second. Every fifth one moves the game's clock (DS:160C), so the game runs at **36 steps a second**. The physics take one step per clock step, however fast the picture is drawn.

Waiting loops are patched to sleep (`host_clock`, `host_idle`). Set `SKYROADS_POLLS=1` to have the program name loops that still spin.

## Useful addresses
| DS | |
|---|---|
| 160C | clock, 36 a second |
| AF2C, AF3C | ship's X (8000 = middle) and height (2800 = on the ground) |
| 9628, 962A | ship's distance: fraction, rows |
| 54B8, 9342, 4576 | speeds: forward, up, sideways |
| 933C, 9600, 5488 | input: speed up or down, steer, jump |
| 933E | road number, 0 to 29 |
| 1638 | the unpacked road, 7 words a row |

| Code | |
|---|---|
| up to 2AEF | playing a road; 225B waits for the next frame |
| 2D03 | draws the road |
| 3AFB, 3BB0 | timer and keyboard interrupts |

## Testing
`skyroads-headless GAME SAVE_FOLDER [SOUND.raw] < script` plays on a simulated clock; the script format is at the top of `src/platform_headless.c`. `tools/check.py` compares the intro and the demo with a digest.

The digest was taken from a version compared with DOSBox 0.74-3, whose window was filmed for a minute. Its pictures were the same pixel for pixel, except where the film caught a picture half drawn.
