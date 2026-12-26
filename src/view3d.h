// The road in 3D, drawn with OpenGL 2.1 into a texture that the window's
// renderer shows like any other picture.
#pragma once
#include <SDL3/SDL.h>

int view3d_init(SDL_Window *w, SDL_Renderer *r);            // 0 if this computer can't
SDL_Texture *view3d_draw(int view, int width, int height);  // NULL if there is no road to show
void view3d_reset(void);                                    // the renderer lost its textures
