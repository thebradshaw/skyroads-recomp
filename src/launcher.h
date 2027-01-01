// The launcher's own parts; see launcher.c.
#pragma once
#include <SDL3/SDL.h>
#include "host.h"

extern SDL_Gamepad *pad;                                // platform_sdl.c: the one in use, or NULL
int gamepad_event(const SDL_Event *e);                  // keeps track of it, 1 if the event was about that
void full_screen(int on);
void next_view(void);
int away(void);                                         // another app is in front: draw nothing
extern int phone;                                       // a phone or tablet: for fingers, on a small screen

// Runs the launcher in the program's window. Returns the game to play, 0 for
// SkyRoads or 1 for the Xmas Special, or -1 to quit.
int launcher_run(SDL_Window *window, SDL_Renderer *renderer, const char *save_dir, int have_3d);

// ui.c: text and shapes, in units of a 1280x720 screen that is fitted into the window
typedef struct { float x, y, w, h; } Box;
typedef struct { u8 r, g, b, a; } Color;
enum { BODY, TITLE };                                   // typefaces
void ui_begin(SDL_Renderer *renderer);
void ui_begin_phone(SDL_Renderer *renderer, float *w, float *h);    // larger units: at least 760x440 from the top left corner; says how many
void ui_forget(void);                                   // the graphics device lost its textures
void ui_point(float *x, float *y);                      // window coordinates to units
void ui_pixels(float *x, float *y);                     // and back
float ui_text_width(int face, float size, const char *text);
void ui_text(int face, float size, float x, float middle, float align, Color c, const char *text);  // align: 0 left, 0.5 centre, 1 right
float ui_paragraph(float size, float x, float y, float width, Color c, const char *text);           // returns its height
void ui_box(Box b, float radius, Color c);
void ui_ring(Box b, float radius, float thick, Color c);
void ui_triangle(float x, float y, float size, int way, Color c);                                   // way: 1 right, -1 left
Color ui_mix(Color a, Color b, float t);

// backdrop.c: the road behind the launcher
void backdrop_draw(SDL_Renderer *renderer, int w, int h, double now);
void backdrop_forget(void);
