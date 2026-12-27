// The level select, completed on both sides for a wide screen.
#pragma once
#include "host.h"

enum { LEVELS_EDGE = 8 };           // so many of the picture's own columns are blended in on both sides

// picture: the level select without a choice, palette: its colours, as the game has them (0 to 63).
// Fills the sides of out and LEVELS_EDGE of the picture's columns there, which is wide x SCREEN_H, with numbers of colours.
void levels_sides(const u8 *picture, const u8 *palette, int wide, u8 *out);
