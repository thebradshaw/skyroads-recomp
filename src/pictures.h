// Pictures from the player's game files, for the launcher.
#pragma once
#include "host.h"

typedef struct { int w, h; u32 *argb; } Picture;
// Picture number n of a file, or no pixels if there is none. see_through: the
// first of its colours is left out. Free the pixels with free().
Picture picture_read(const GameFile *f, int n, int see_through);
