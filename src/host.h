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
void host_reset(void);                                 // before another game after the first
void host_run(const Options *o);
void host_key(u8 scancode, int extended, int down);   // set-1 scancodes
void host_quit(int code);
void host_picture(u32 *argb);                         // newest picture, SCREEN_W x SCREEN_H
int host_quitting(void);
void host_idle(void);                                 // show the picture and wait for the next tick
enum { ON_INTRO, ON_MAIN_MENU, ON_CONTROLS, ON_HELP, ON_ROADS, ON_ROAD, ON_DEMO };     // ON_ROADS: choosing one
int host_screen(void);                                // which of them the game shows
void host_menu(int menu);                             // tells that a menu waits for a key
void host_clock(void);                                // the same, but only if the game's clock stands still
void host_pause(void);                                // the same as host_idle, while the game is paused
int host_paused(void);
int host_road_chosen(void);                           // 0 to 29, where the choice of a road stands
void host_road(int event);
void host_logo(int sliding);
void host_levels(int on);
enum { ROAD_SONGS = 12 };
extern int host_road_songs;                           // which of them may play, a bit for each
u16 host_road_song(u16 drawn);                        // another one if that may not
int host_no_song(int song);                           // 1 if a road shall have none
u16 host_peek(u16 at);                                // a word of the game's data
void host_poke(u16 at, u16 value);

// A road as the 3D view sees it. Lengths across and up are in pixels of the
// original's picture at the ship; along the road they are in rows of blocks.
enum { ROAD_ROWS = 863, ROAD_COLUMNS = 7, SEEN_THROUGH = 129 };
enum { SHIP_FLYING, SHIP_CRASHED, SHIP_FELL = 3, SHIP_NO_FUEL, SHIP_NO_AIR };
typedef struct {
    double time;             // on plat_time()'s clock
    double z;                // rows from the start
    float x, y;              // from the middle of the road, and above the ground
    float speed;             // 0 to 1
    float fuel, air;         // 0 to 1
    int state, burst;        // steps since the explosion began, or 0
    int picture;             // of the ship, in Road.ship
    int jump_help;           // the Jump-O Master is steering
    int finished;            // steps since the end of the road, or 0
} Step;
enum { SHIP_WIDE = 29, SHIP_HIGH = 24, BLAST_FRAMES = 14, SHIP_PICTURES = BLAST_FRAMES + 7 * 3 * 3, BLAST_STEPS = 3, SHADOWS = 5, SHADOW_LONG = 9 };
typedef struct {
    int id;                  // changes with every start, 0 = not on a road
    int length;              // rows
    int gravity;             // as on the dashboard
    u16 cells[ROAD_ROWS][ROAD_COLUMNS];   // low byte: colours of the ground and of the block's top, high byte: kind
    u8 colours[256][3];
    u8 scene[SCREEN_H][SCREEN_W];         // the space behind the road (its first SEEN_THROUGH lines) and the dashboard
    u8 ship[SHIP_PICTURES][SHIP_HIGH][SHIP_WIDE];           // the explosion, then the ship: in 7 places across, level, climbing or falling, 3 flames. 0 = nothing there
    u8 shadow[SHADOWS][SHADOW_LONG][SHIP_WIDE];             // the ship's shadow, smaller and smaller with its height
} Road;
int host_road_steps(Step *before, Step *latest, float *light);   // the road's id; light: 0 = faded out
void host_road_info(Road *out);
void host_colours(u32 *argb);                         // and what those numbers look like now
void host_shown(u8 *out);                              // the game's screen, as numbers of colours

// What wide screens need of the title and of the choice of a road.
typedef struct {
    float way;                              // of its two halves: 1 = just setting out, 0 = there
    int first_colour, first, lines;                       // where it is on the screen
    u8 picture[SCREEN_H][SCREEN_W];         // numbers of colours, nothing where they are below first_colour
} Logo;
int host_logo_sliding(Logo *out);                      // 0 if it isn't
int host_levels_shown(u8 *picture, u8 *palette);       // its colours are 0 to 63; returns 0 if no road is being chosen

void host_dashboard(u32 *argb);           // dashboard and messages alone, the rest transparent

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
extern int audio_music, audio_effects;      // volumes, 0 to 100
void audio_init(void);                      // silence; no sound may be playing yet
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
