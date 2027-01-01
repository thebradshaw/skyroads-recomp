// Fingers on the picture of the game: controls on a road, and choosing in the menus by tapping.
#pragma once
#include <SDL3/SDL.h>

void touch_start(void);                                 // before a game: no finger counts yet
// Returns 1 if the event came from a finger. picture: where the game's picture is, in pixels.
int touch_event(const SDL_Event *e, SDL_Renderer *renderer, const SDL_FRect *picture);
void touch_other_input(void);                           // a key or button was used: hide the controls
int touch_held(int action);                             // A_LEFT to A_JUMP
void touch_draw(SDL_Window *window, SDL_Renderer *renderer);
void touch_insets(SDL_Window *window, SDL_Renderer *renderer, float *left, float *right);    // covered by a camera or round corners, in units
