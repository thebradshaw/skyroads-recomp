// Interface between the emulated PC (host.c), its sound cards (audio.c) and
// whatever shows the picture and reads the keyboard (platform_*.c).
#pragma once
#include "x86.h"
#include "patch.h"
#include <stdio.h>

#define SCREEN_W 320
#define SCREEN_H 200

typedef struct {
    const char *save_dir;    // folder for the game's settings and progress
} Options;

// Game side
void host_run(const Options *o);
void host_key(u8 scancode, int extended, int down);   // set-1 scancodes
void host_quit(int code);
void host_picture(u32 *argb);                         // newest picture, SCREEN_W x SCREEN_H
int host_quitting(void);
void host_idle(void);                                 // show the picture and wait for the next tick
enum { ON_INTRO, ON_MAIN_MENU, ON_OTHER_MENU, ON_ROAD, ON_DEMO };
int host_screen(void);                                // which of them the game shows
void host_menu(int menu);                             // tells that a menu waits for a key
void host_clock(void);                                // the same, but only if the game's clock stands still
u16 host_peek(u16 at);                                // a word of the game's data
void host_poke(u16 at, u16 value);

// Platform side
void plat_init(const Options *o);
void plat_ready(void);               // the sound mixer may be called from here on
double plat_time(void);              // seconds since start
void plat_pump(void);                // read input, may call host_key
void plat_wait(double until);        // sleep until plat_time() reaches this
void plat_video_lock(void);          // held while the picture is handed over
void plat_video_unlock(void);
void plat_audio_lock(void);
void plat_audio_unlock(void);
void plat_shutdown(void);
void fatal(const char *fmt, ...);

// The sound cards. `when` is on plat_time()'s clock.
#define RATE 48000
void audio_init(void);
void audio_opl(double when, u8 reg, u8 value);
void audio_sample(double when, const u8 *data, int size, int hz);     // 8 bits, unsigned; size 0 for silence
void audio_mix(s16 *stereo, int frames);    // called with the audio lock held

// The player's game files (data.c), in a folder or still in a ZIP. They are only ever read.
typedef struct { u8 *data; u32 size; } GameFile;
int data_set_source(const char *path);              // 1 if there is a version of the game here that this port knows
const GameFile *data_open(const char *name);
const GameFile *data_program(void);
int data_is_xmas(void);
int find_file(const char *dir, const char *name, char *out, size_t n);
u8 *zip_read(const u8 *zip, u32 size, const char *name, u32 *out_size);   // zip.c: unpacks one file, or NULL
