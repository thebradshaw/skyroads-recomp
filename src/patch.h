// What the translated game shares with this port. The host includes this file
// as usual; the text of it is also handed to the compiler that builds the game
// (compile.c), so it can only use the C language itself.
#pragma once

enum { MAIN_MENU, CONTROLS_MENU, HELP_MENU, ROADS_MENU };           // which menu waits for a key
enum { ROAD_READY, ROAD_STEP, ROAD_FINISHED, ROAD_LEFT };   // what happens on a road

// The processor's state and the game's memory, owned by the host.
#define GAME_DATA(X) \
    X(Regs, R, R) X(Seg, S_es, S_es) X(Seg, S_cs, S_cs) X(Seg, S_ss, S_ss) X(Seg, S_ds, S_ds) X(Seg, S_fs, S_fs) X(Seg, S_gs, S_gs) \
    X(u16, R_ip, R_ip) X(u16, R_cs, R_cs) X(int, cf, cf) X(int, of, of) X(int, df, df) X(u32, zr, zr) X(s32, sg, sg) X(int, fuel, fuel) \
    X(u8, mem, mem[0])

// Functions of the host: first what translated instructions use, then what patches.c uses.
#define GAME_CALLS(X) \
    X(u8, vga_read, (u16)) X(void, vga_write, (u16, u8)) \
    X(u8, port_in8, (u16)) X(u16, port_in16, (u16)) X(void, port_out8, (u16, u8)) X(void, port_out16, (u16, u16)) \
    X(void, host_poll, (int)) X(void, host_int, (int)) X(void, dispatch, (u16)) \
    X(void, redirect, (u16)) X(void, bad_code, (int)) X(void, divide_error, (void)) \
    X(void, host_idle, (void)) X(void, host_clock, (void)) X(void, host_pause, (void)) X(void, host_menu, (int)) X(void, host_road, (int)) \
    X(void, host_logo, (int)) X(void, host_levels, (int)) \
    X(u16, host_road_song, (u16)) X(int, host_no_song, (int))
