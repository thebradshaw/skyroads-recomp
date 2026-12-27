// The level select, completed on both sides for a wide screen. Its backdrop is
// a blue stone without any order, so more of it can be made from what there is:
// patches of the free areas are laid from the picture's edges outwards, each
// chosen to go with its neighbours and cut along the line where they differ
// least. The original's picture gives the colours, and nothing repeats in rows.
#include <stdlib.h>
#include <string.h>
#include "levels.h"

enum { PATCH = 22, OVER = LEVELS_EDGE - 1, STEP = PATCH - OVER, MARGIN = OVER, MOST_WIDE = SCREEN_W * 2, MOST_PATCHES = 1000 };
static const struct { int x0, y0, x1, y1; } areas[] = {{122, 0, 167, 60}, {122, 152, 167, 200}, {282, 0, 319, 200}};    // free of pictures and of the stone's own letters

static const u8 *rgb;
static u32 seed;
static struct { int x, y; } used[MOST_PATCHES];
static int used_count;
static int dice(int n) { seed = seed * 1103515245 + 12345; return (int)(seed >> 16 & 0x7FFF) % n; }

static int unlike(int a, int b) {
    int sum = 0;
    for (int k = 0; k < 3; k++) { int d = rgb[a * 3 + k] - rgb[b * 3 + k]; sum += d * d; }
    return sum;
}

// A long name of a world may reach into the areas. The stone is blue, letters are grey.
static int is_stone(const u8 *picture, int sx, int sy) {
    for (int y = sy; y < sy + PATCH; y++) for (int x = sx; x < sx + PATCH; x++) {
        const u8 *c = rgb + picture[y * SCREEN_W + x] * 3;
        if (c[0] >= c[2]) return 0;
    }
    return 1;
}

// Cuts through the overlap from one end to the other: keep[i] pixels stay as they are in line i.
static void cut(int cost[PATCH][OVER], int keep[PATCH]) {
    int total[PATCH][OVER];
    for (int i = 0; i < PATCH; i++) for (int j = 0; j < OVER; j++) {
        int best = 0;
        if (i) {
            best = total[i - 1][j];
            if (j && total[i - 1][j - 1] < best) best = total[i - 1][j - 1];
            if (j + 1 < OVER && total[i - 1][j + 1] < best) best = total[i - 1][j + 1];
        }
        total[i][j] = cost[i][j] + best;
    }
    int at = 0;
    for (int j = 1; j < OVER; j++) if (total[PATCH - 1][j] < total[PATCH - 1][at]) at = j;
    for (int i = PATCH - 1; i >= 0; i--) {
        keep[i] = at;
        if (!i) break;
        int next = at;
        if (at && total[i - 1][at - 1] < total[i - 1][next]) next = at - 1;
        if (at + 1 < OVER && total[i - 1][at + 1] < total[i - 1][next]) next = at + 1;
        at = next;
    }
}

// Grows one side. stone: column 0 is the farthest inside the picture, the first MARGIN columns are the picture's own.
// The picture's outermost column has a hard edge, so it is replaced as well.
static void grow(const u8 *picture, int columns, int mirrored, u8 (*stone)[MOST_WIDE]) {
    for (int x = 0; x + OVER < columns; x += STEP) for (int y = 0; y < SCREEN_H; y += STEP) {
        long best = -1;
        int bx = 0, by = 0;
        #define SOURCE(x, y) picture[(y) * SCREEN_W + (x)]
        #define FROM(sx, sy, i, j) SOURCE(mirrored ? (sx) + PATCH - 1 - (i) : (sx) + (i), (sy) + (j))
        for (int a = 0; a < (int)(sizeof areas / sizeof *areas); a++)
            for (int sy = areas[a].y0 + dice(3); sy + PATCH <= areas[a].y1; sy += 3) for (int sx = areas[a].x0 + dice(2); sx + PATCH <= areas[a].x1; sx += 2) {
                if (!is_stone(picture, sx, sy)) continue;
                long sum = 0;
                for (int j = 0; j < PATCH && y + j < SCREEN_H; j++) {
                    for (int i = 0; i < OVER; i++) sum += unlike(stone[y + j][x + i], FROM(sx, sy, i, j));
                    if (y && j < OVER) for (int i = OVER; i < PATCH && x + i < MOST_WIDE; i++) sum += unlike(stone[y + j][x + i], FROM(sx, sy, i, j));
                }
                int again = 0;                          // the same stone twice would show
                for (int u = 0; u < used_count; u++) again += abs(used[u].x - sx) < 9 && abs(used[u].y - sy) < 9;
                sum = (sum + 4000) * (1 + again);
                if (best < 0 || sum < best) { best = sum; bx = sx; by = sy; }
            }
        if (used_count < MOST_PATCHES) { used[used_count].x = bx; used[used_count++].y = by; }
        int cost[PATCH][OVER], side[PATCH], top[PATCH] = {0};
        for (int j = 0; j < PATCH; j++) for (int i = 0; i < OVER; i++) cost[j][i] = y + j < SCREEN_H ? unlike(stone[y + j][x + i], FROM(bx, by, i, j)) : 0;
        cut(cost, side);
        if (y) {
            for (int i = 0; i < PATCH; i++) for (int j = 0; j < OVER; j++) cost[i][j] = unlike(stone[y + j][x + i], FROM(bx, by, i, j));
            cut(cost, top);
        }
        for (int j = 0; j < PATCH && y + j < SCREEN_H; j++) for (int i = 0; i < PATCH; i++) if (i >= side[j] && j >= top[i]) stone[y + j][x + i] = FROM(bx, by, i, j);
    }
}

void levels_sides(const u8 *picture, const u8 *palette, int wide, u8 *out) {
    static u8 stone[SCREEN_H][MOST_WIDE];
    int side = (wide - SCREEN_W) / 2;
    rgb = palette;
    seed = 1993;
    used_count = 0;
    for (int right = 0; right < 2; right++) {
        memset(stone, 0, sizeof stone);
        for (int y = 0; y < SCREEN_H; y++) for (int i = 0; i < MARGIN; i++) stone[y][i] = SOURCE(right ? SCREEN_W - 1 - MARGIN + i : MARGIN - i, y);
        grow(picture, MARGIN + side + 1, !right, stone);
        for (int y = 0; y < SCREEN_H; y++) for (int i = 0; i < side + LEVELS_EDGE; i++) out[y * wide + (right ? wide - side - LEVELS_EDGE + i : side + LEVELS_EDGE - 1 - i)] = stone[y][i];
    }
}
