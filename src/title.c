// The title screen, completed on both sides for a wide screen. Its road is cut
// off by the original's narrow picture: here the outer tiles go on to where the
// road's edges would meet them, and the clouds go on beyond. All of it is made
// from the picture itself, so it fades and changes with it.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "title.h"

static const float MIDDLE = 160.5f, HORIZON = 46.4f, TILE = 0.754f, ROAD_HALF = 2.94f;     // a tile grows by TILE with every line

static u8 clean[SCREEN_H][SCREEN_W];            // the title without letters or the ship
static int have_clean;

static float tile(float y) { return (y + 0.5f - HORIZON) * TILE; }

static int is_road(float x, float y) { return y > HORIZON && fabsf(x + 0.5f - MIDDLE) < ROAD_HALF * tile(y); }

static int same(u32 a, u32 b) {                 // about the same colour
    int far = 0;
    for (int k = 0; k < 24; k += 8) far += abs((int)(a >> k & 255) - (int)(b >> k & 255));
    return far < 40;
}

static int title_shown(const u8 *s, const u32 *colours) {
    #define AT(x, y) colours[s[(y) * SCREEN_W + (x)]]
    u32 blue = AT(1, 199), purple = AT(4, 170);
    // Blue tiles at the bottom corners, purple ones above them, and no other light at the sides.
    return (blue & 255) > 8 && (purple & 255) > 4 && !same(blue, purple >> 1 & 0x7F7F7F) && (blue >> 8 & 255) > (purple >> 8 & 255) + 4
        && same(blue, AT(318, 199)) && same(blue, AT(60, 199)) && same(purple, AT(315, 170)) && same(AT(3, 130), AT(316, 130))
        && (AT(3, 130) >> 8 & 255) > (purple >> 8 & 255) + 4 && !(AT(3, 100) >> 8 & 0xFF) && !(AT(316, 100) >> 8 & 0xFF);
    #undef AT
}

// The colour beyond the picture's left edge or, mirrored, its right one. off: pixels from the edge, from 0.
static u8 beyond(int off, int y, int right) {
    #define PICTURE(x, y) clean[y][right ? SCREEN_W - 1 - (x) : (x)]
    int x = -1 - off;
    if (is_road(x, y)) {
        // The same tile goes on, or the one outside it, which looks like the one in the middle. Keep the pattern of its dots.
        float across = (MIDDLE - x) / tile(y);
        int edge_inside = (MIDDLE - 8) / tile(y) < 1.5f, dots = (off + 1) & 3;
        if (across > 1.5f && edge_inside) return PICTURE(156 + 3 - dots, y);
        return PICTURE(3 - dots, y);
    }
    // The clouds: the nearest ones turned around, and slid down so that their streaks go straight on across the edge.
    int from = (int)(off * 0.55f + 4 * sinf(off * 0.06f)), line = y + (int)(off * 1.5f + 5 * sinf(off * 0.045f));
    int last = (int)(HORIZON + (MIDDLE - from) / ROAD_HALF / TILE) - 3;     // of the sky there
    line %= 2 * last;
    if (line > last) line = 2 * last - line;
    return PICTURE(from, line);
    #undef PICTURE
}

// The original's logo comes from both edges of the picture at once: every other line from the right, the
// rest from the left. Here they set out from the edges of the wide screen and arrive at the same time.
static void slide(const Logo *logo, const u32 *colours, int wide, u32 *out) {
    int side = (wide - SCREEN_W) / 2, left = SCREEN_W, right = 0;
    for (int y = 0; y < logo->lines; y++) for (int x = 0; x < SCREEN_W; x++) if (logo->picture[y][x] >= logo->first_colour) {
        if (x < left) left = x;
        if (x > right) right = x;
    }
    int start[2] = {SCREEN_W + side - left, -(right + 1 + side)};
    for (int y = 0; y < logo->lines; y++) {
        int at = side + (int)floorf(start[y & 1] * logo->way + 0.5f);
        for (int x = 0; x < SCREEN_W; x++) {
            int c = logo->picture[y][x];
            if (c >= logo->first_colour && x + at >= 0 && x + at < wide) out[(logo->first + y) * wide + x + at] = colours[c];
        }
    }
}

void title_forget(void) { have_clean = 0; }

int title_wide(const u8 *screen, const u32 *colours, const Logo *logo, int wide, u32 *out) {
    if (!title_shown(screen, colours)) return 0;
    if (!have_clean) { memcpy(clean, screen, sizeof clean); have_clean = 1; }
    if (logo) screen = clean[0];
    int side = (wide - SCREEN_W) / 2;
    for (int y = 0; y < SCREEN_H; y++) {
        u32 *row = out + y * wide;
        for (int x = 0; x < side; x++) row[x] = colours[beyond(side - 1 - x, y, 0)];
        for (int x = 0; x < SCREEN_W; x++) row[side + x] = colours[screen[y * SCREEN_W + x]];
        for (int x = side + SCREEN_W; x < wide; x++) row[x] = colours[beyond(x - side - SCREEN_W, y, 1)];
    }
    if (logo) slide(logo, colours, wide, out);
    return 1;
}
