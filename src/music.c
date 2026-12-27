// MUZAX.LZS begins with three words for each song: where it is, how many
// instruments it has and its size. A song is packed like the pictures. Its
// instruments come first, 16 bytes each, then commands of two bytes: what to do
// and the channel, and a value. Channels 6 to 10 are the AdLib's drums.
#include "music.h"
#include "pictures.h"
#include <stdlib.h>

enum { PAUSE, INSTRUMENT, NOTE, SILENCE, VOLUME, REPEAT, MARK };        // commands
enum { CHANNELS = 11, DRUMS = 6, TICKS = 180, MOST = 0x4000 };
static const u8 first_half[CHANNELS] = {0, 1, 2, 8, 9, 10, 16, 20, 18, 21, 17}, second_half[CHANNELS] = {3, 4, 5, 11, 12, 13, 19, 255, 255, 255, 255};
static const u8 voices[CHANNELS] = {0, 1, 2, 3, 4, 5, 6, 7, 255, 8, 255};      // the chip's channels

static u8 song[MOST];
static u32 size, start, at, mark;
static u8 playing[CHANNELS], drums;
static double next;                     // tick
static u8 tables[0xD00];                // the program's own: volumes, notes and the first drums

static u32 word(const u8 *p) { return p[0] | p[1] << 8; }
static void out(int reg, int value) { audio_opl(next, (u8)reg, (u8)value); }

static int load(int n, u8 *to, u32 *commands) {         // returns its size
    const GameFile *f = data_open("MUZAX.LZS");
    if (n < 0 || n >= SONGS || !f || f->size < SONGS * 6) return 0;
    const u8 *head = f->data + n * 6;
    u32 from = word(head), bytes = word(head + 4);
    *commands = word(head + 2) * 16;
    if (!bytes || bytes > MOST || from >= f->size || *commands >= bytes) return 0;
    return picture_unpack(f->data + from, f->size - from, to, bytes) ? bytes : 0;
}

static void silence(int c) {
    if (c < DRUMS) out(0xB0 + c, 0);
    else out(0xBD, drums &= ~(0x10 >> (c - DRUMS)));
}

static void instrument(int c, const u8 *i) {
    silence(c);
    for (int k = 0; k < 5; k++) out((k == 4 ? 0xE0 : 0x20 + k * 0x20) + first_half[c], i[k]);
    if (second_half[c] != 255) for (int k = 0; k < 5; k++) out((k == 4 ? 0xE0 : 0x20 + k * 0x20) + second_half[c], i[5 + k]);
    if (voices[c] != 255) out(0xC0 + voices[c], i[10]);
}

static void note(int c, int n) {
    silence(c);
    if (c <= DRUMS) {
        out(0xA0 + c, tables[0xC77 + n % 12]);
        out(0xB0 + c, tables[0xC83 + n % 12] | (n / 12 + 2) << 2 | (c < DRUMS ? 0x20 : 0));
    }
    if (c >= DRUMS) out(0xBD, drums |= 0x10 >> (c - DRUMS));
}

static void loudness(int half, u8 level, int volume) {
    int v = (level & 63) + tables[0xC48 + (volume < 31 ? volume : 30)];
    out(0x40 + half, (v > 63 ? 63 : v) | (level & 0xC0));
}

static void volume(int c, int v) {
    const u8 *i = song + playing[c] * 16;
    if (second_half[c] != 255) loudness(second_half[c], i[6], v);
    if (second_half[c] == 255 || (i[10] & 1)) loudness(first_half[c], i[1], v);
}

static void quiet(void) {
    for (int r = 0x40; r <= 0x55; r++) out(r, 63);
    drums = 0xE0;
    for (int c = 7; c >= 0; c--) silence(c);
}

int music_play(int n) {
    size = 0;
    plat_audio_lock();
    audio_init();
    plat_audio_unlock();
    const GameFile *exe = data_program();
    u32 data = exe ? word(exe->data + 8) * 16 + 0x66E0 : 0;       // where the program's data segment begins
    if (!exe || data + sizeof tables > exe->size) return 0;
    memcpy(tables, exe->data + data, sizeof tables);
    size = load(n, song, &start);
    if (!size) return 0;
    memset(playing, 0, sizeof playing);
    at = mark = start;
    next = plat_time() + 0.05;
    quiet();
    out(0x01, 0x20);
    out(0x08, 0);
    for (int c = 7; c < CHANNELS; c++) instrument(c, tables + 0xC90 + (c - 7) * 11);
    out(0xA8, 0xAC);
    out(0xB8, 0x0C);
    out(0xA7, 0x02);
    out(0xB7, 0x0D);
    return 1;
}

void music_run(double until) {
    if (size && next < until - 1) next = until;         // the computer was asleep
    while (size && next < until) {
        int wait = 0;
        for (int most = 1000; !wait && most--;) {
            if (at + 2 > size) at = mark;
            int c = song[at] >> 4, what = song[at] & 7, v = song[at + 1];
            at += 2;
            if (what == PAUSE) wait = v;
            else if (what == REPEAT) at = mark;
            else if (what == MARK) mark = at;
            else if (c >= CHANNELS || what > MARK) continue;
            else if (what == INSTRUMENT) { if (v * 16u < start) { playing[c] = v; instrument(c, song + v * 16); } }
            else if (what == NOTE) note(c, v);
            else if (what == SILENCE) silence(c);
            else if (what == VOLUME) volume(c, v);
        }
        next += (wait ? wait : 1) / (double)TICKS;
    }
}

double music_length(int n) {
    static u8 other[MOST];
    u32 from, ticks = 0, bytes = load(n, other, &from);
    for (; from + 2 <= bytes && (other[from] & 7) != REPEAT; from += 2) if ((other[from] & 7) == PAUSE) ticks += other[from + 1];
    return ticks / (double)TICKS;
}
