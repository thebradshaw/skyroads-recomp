// The game's pictures: a CMAP with up to 256 colours, then a PICT that is packed.
#include "pictures.h"
#include <stdlib.h>

typedef struct { const u8 *in; u32 size, at; } Bits;     // at counts bits, the highest of a byte first

static u32 take(Bits *b, int n) {
    u32 v = 0;
    for (; n--; b->at++) v = v << 1 | (b->at / 8 < b->size ? b->in[b->at / 8] >> (7 - b->at % 8) & 1 : 0);
    return v;
}

// Three numbers of bits come first: for the length of a repeat, for one that
// begins near and for one that begins far back. Returns the bytes it read.
u32 picture_unpack(const u8 *in, u32 size, u8 *out, u32 n) {
    if (size < 3 || in[0] > 16 || in[1] > 16 || in[2] > 16) return 0;
    Bits b = {in, size, 24};
    for (u32 at = 0; at < n;) {
        if (b.at / 8 >= size) return 0;
        int far = take(&b, 1);
        if (far && take(&b, 1)) { out[at++] = (u8)take(&b, 8); continue; }
        u32 back = 2 + (far ? take(&b, in[2]) + (1u << in[1]) : take(&b, in[1])), count = take(&b, in[0]) + 2;
        if (back > at) return 0;
        for (; count-- && at < n; at++) out[at] = out[at - back];
    }
    return (b.at + 7) / 8;
}

Picture picture_read(const GameFile *f, int n, int see_through) {
    Picture p = {0};
    u32 colours[256] = {0}, at = 0;
    while (f && at + 10 < f->size) {
        const u8 *d = f->data + at;
        if (!memcmp(d, "CMAP", 4)) {
            u32 count = d[4];
            if (at + 5 + count * 5 > f->size) break;
            for (u32 i = 0; i < count; i++) {
                colours[i] = 0xFF;
                for (int k = 0; k < 3; k++) { u8 v = d[5 + i * 3 + k] & 63; colours[i] = colours[i] << 8 | (v << 2 | v >> 4); }
            }
            at += 5 + count * 5;
        } else if (!memcmp(d, "PICT", 4)) {
            int h = d[6] | d[7] << 8, w = d[8] | d[9] << 8;
            if (!w || !h || w > SCREEN_W || h > SCREEN_H) break;
            u8 *px = malloc(w * h);
            u32 used = px ? picture_unpack(d + 10, f->size - at - 10, px, w * h) : 0;
            if (used && !n-- && (p.argb = malloc(w * h * 4))) {
                for (int i = 0; i < w * h; i++) p.argb[i] = see_through && !px[i] ? 0 : colours[px[i]];
                p.w = w;
                p.h = h;
            }
            free(px);
            if (!used || p.argb) break;
            at += 10 + used;
        } else break;
    }
    return p;
}
