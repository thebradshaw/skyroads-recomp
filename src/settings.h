// The player's settings, kept as "name=value" lines in settings.ini.
#pragma once

enum { A_LEFT, A_RIGHT, A_UP, A_DOWN, A_JUMP, A_START, A_BACK, A_PAUSE, A_COUNT };

enum { VIEW_CHASE, VIEW_COCKPIT, VIEW_CLASSIC, VIEW_ORIGINAL, VIEW_COUNT };

enum { PIXELS_ORIGINAL, PIXELS_FINE, PIXELS_SMOOTH, PIXELS_COUNT };

enum { SHIP_REDRAWN, SHIP_ORIGINAL, SHIP_COUNT };

enum { HUD_AUTO, HUD_FULL, HUD_DIAL, HUD_NONE, HUD_COUNT };

typedef struct {
    int crt;               // look of an old monitor
    int fullscreen;
    int view;              // on a road: VIEW_...
    int wide;              // the 3D view and the title fill a wide screen
    int pixels;            // of the 3D view: PIXELS_...
    int ship;              // in the 3D view: SHIP_...
    int hud;               // the instruments in the 3D view: HUD_...
    int fps;               // most pictures a second, 0 = as many as the display shows
    int music, effects;    // volumes, 0 to 100
    int songs;             // for the roads: a bit for each that may play
    int touch;             // on a road a finger steers on: 0 = a stick that follows it, 1 = arrows that stay in place
    int touch_size;        // of those controls: 0 small, 1 medium, 2 large
    int last;              // the game played last: 0 = SkyRoads, 1 = Xmas Special
    char game[2][1024];    // the player's copies of the two, each a folder or a ZIP
    int key[A_COUNT][2];   // SDL scancodes, 0 = none
    int pad[A_COUNT][2];   // SDL gamepad buttons (what they do depends on the screen, see platform_sdl.c), 100 = left trigger, 101 = right trigger, -1 = none
} Settings;
extern Settings cfg;
void settings_load(const char *dir);
void settings_save(void);
void settings_reset_controls(void);
int settings_set(const char *line);      // "name=value"; 0 if there is no such setting
