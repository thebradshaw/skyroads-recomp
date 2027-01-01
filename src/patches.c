// Facts about SKYROADS.EXE that the translator can't discover by itself, and
// this port's own changes to the game.
#include "recomp.h"

// Functions reached only through stored pointers.
const u16 extra_entries[] = {
    0x3AF8, 0x3AFB, 0x3BB0,                                 // disk error, timer and keyboard interrupts
    0x2E50, 0x303D, 0x2E9F, 0x2EE1, 0x2F3C, 0x2FB0, 0x3AAD, // the kinds of road blocks, table at DS:0B7F
    0x348B, 0x3137, 0x3174, 0x323F,                         // drawing the road on VGA
    0x3462, 0x3083, 0x30D9, 0x31BF,                         // and on EGA
    0x3633, 0x36D7,                                         // copying the picture to the screen
    0x58F8, 0x58FD, 0x5955, 0x59B3, 0x59F1, 0x5A26, 0x5A2D, 0x5A34,     // music commands, table at DS:0C67
};
const int extra_entry_count = sizeof extra_entries / sizeof *extra_entries;

// Constants inside instructions that the program overwrites as it runs, to save
// time in its drawing loops and in its unpacker.
const u16 changed_constants[] = {0x3CD9, 0x3CE4, 0x3D57, 0x3D5E, 0x3D62, 0x3D6F, 0x3EBE, 0x41CD, 0x6699, 0x66A3, 0x66C6, 0x66CB};
const int changed_constant_count = sizeof changed_constants / sizeof *changed_constants;

// C code run just before the instruction at an address. It sees the game's
// registers and may jump to other instructions of the same function (goto Lxxxx).
// It can use what patch.h lists.
const Patch patches[] = {
    // The game waits by looking at its clock or its keys over and over. Sleep instead.
    {0x0E4B, "host_clock();"},
    {0x225B, "host_clock();"},                              // the next frame of a road
    {0x444C, "host_clock();"},
    {0x47B1, "host_clock();"},
    // Animations that were drawn as fast as the computer could. The picture only
    // depends on the clock, so once for each step of it is enough.
    {0x432E, "host_clock();"},                              // fading
    {0x484A, "host_clock();host_logo(1);"},                 // the title sliding in
    {0x48E6, "host_logo(0);"},                              // and there it is
    {0x203C, "host_idle();"},                               // pause: until P is let go,
    {0x2050, "host_pause();"},                              // until any key is pressed,
    {0x2125, "host_idle();"},                               // and until all are let go
    // Gamepad buttons and fingers mean different things in each menu.
    {0x4FC2, "host_menu(MAIN_MENU);"},
    {0x4CC0, "host_menu(CONTROLS_MENU);"},                  // Controls
    {0x4DE8, "host_menu(HELP_MENU);"},                      // Help
    {0x52C5, "host_menu(ROADS_MENU);"},                     // choosing a road
    // Wide screens complete the choice of a road.
    {0x526F, "host_levels(1);"},                            // drawn, about to fade in
    {0x5361, "host_levels(0);"},                            // faded out
    // What the 3D view needs to know.
    {0x2C35, "host_road(ROAD_READY);"},                     // drawn, about to fade in
    {0x0BE3, "host_road(ROAD_STEP);"},                      // drawing a picture of the road
    {0x0E58, "host_road(ROAD_FINISHED);"},                  // flying on after the end
    {0x2CA5, "host_road(ROAD_LEFT);"},                      // faded out
    // The game starts every road with one of 12 songs, drawn by lot. The player may have some of them left out, or all.
    {0x02C0, "R.di=host_road_song(R.di);"},
    {0x57C7, "if(host_no_song(r16(S_ss.base,(u16)(R.bp+4))))goto L5872;"},      // about to load one
    // Whatever the game's Controls menu says, play with the keys, which gamepads
    // press too. There is no DOS joystick or mouse, so the ship would not react.
    {0x0710, "if(R.ax==1||R.ax==2)R.ax=0;"},                // getting the device ready
    {0x0755, "if(R.ax==1||R.ax==2)R.ax=0;"},                // reading it
};
const int patch_count = sizeof patches / sizeof *patches;
