// The title screen, completed on both sides for a wide screen.
#pragma once
#include "host.h"

// screen: the game's picture, as numbers of colours. Fills out, which is wide x SCREEN_H, and
// returns 1 if the title is on the screen. logo: while it slides in, otherwise NULL.
void title_forget(void);                    // another game, with another title
int title_wide(const u8 *screen, const u32 *colours, const Logo *logo, int wide, u32 *out);
