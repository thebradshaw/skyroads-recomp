// The ship as small drawings from many angles.
#pragma once
#include "x86.h"

enum { SPRITE_WIDE = 56, SPRITE_HIGH = 48 };        // the ship's place on the road is in the middle

// Angles in radians: from above, turned to the right, nose up, rolled to the right.
// size: how many of the original's pixels one of these is. Rows are 1.2 times as high as columns.
void ship_sprite(float above, float turn, float nose, float roll, float size, u32 *argb);
// Copies one with its engines as in the original's three pictures: 0 to 2, or -1 with the engines off.
void ship_flames(const u32 *argb, int flame, u32 *out);
