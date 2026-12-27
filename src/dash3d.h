// The dashboard as a 3D model.
#pragma once
#include "host.h"

typedef struct { float x, y, near, order; float colour[4]; } DashVertex;     // x and y in the original's pixels, near: 0 far to about 1

// The still parts, coloured after the player's copy of the original. Returns how many vertices there are.
int dash_build(const Road *road, const DashVertex **out);
// The dials, displays and lights, as the game shows them now. shown: the game's screen.
int dash_live(const Road *road, const u8 *shown, const DashVertex **out);
