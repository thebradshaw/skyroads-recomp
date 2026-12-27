// The sound cards of the emulated PC: an AdLib for music and a Sound Blaster
// for effects. The game talks to them from its own thread. What it does is noted
// down with its time and played back LATENCY later at exactly that distance, so
// that the rhythm doesn't depend on when either thread happens to run.
#include "host.h"
#include "../third_party/nuked/opl3.h"
#include <stdlib.h>

#define LATENCY 0.04

typedef struct { double when; u8 reg, value; u8 *data; int size, hz; } Event;   // data: a sample; hz 0: a register
static Event queue[8192];
static unsigned head, tail;
static opl3_chip chip;
static double now = -1;                     // the time of the next output sample
static struct { u8 *data; int size, hz; double pos; } voice;    // the card plays one sample at a time

int audio_music = 100, audio_effects = 100;

void audio_init(void) {
    while (tail != head) free(queue[tail++ % (sizeof queue / sizeof *queue)].data);
    free(voice.data);
    voice.data = NULL;
    OPL3_Reset(&chip, RATE);
}

static void add(Event e) {
    plat_audio_lock();
    if (head - tail < sizeof queue / sizeof *queue) queue[head++ % (sizeof queue / sizeof *queue)] = e;
    else free(e.data);
    plat_audio_unlock();
}

void audio_opl(double when, u8 reg, u8 value) { add((Event){.when = when, .reg = reg, .value = value}); }

void audio_sample(double when, const u8 *data, int size, int hz) {
    u8 *copy = size ? malloc(size) : NULL;
    if (copy) memcpy(copy, data, size);
    add((Event){.when = when, .data = copy, .size = copy ? size : 0, .hz = hz});
}

static void play(const Event *e) {
    if (!e->hz) { OPL3_WriteReg(&chip, e->reg, e->value); return; }
    free(voice.data);
    voice.data = e->data;
    voice.size = e->size;
    voice.hz = e->hz;
    voice.pos = 0;
}

void audio_mix(s16 *out, int frames) {
    double want = plat_time() - LATENCY;
    if (now < want - 0.06 || now > want + 0.06) now = want;
    for (; frames--; out += 2) {
        while (tail != head && queue[tail % (sizeof queue / sizeof *queue)].when <= now) play(&queue[tail++ % (sizeof queue / sizeof *queue)]);
        s16 fm[2];
        OPL3_GenerateResampled(&chip, fm);
        double fx = 0;
        if (voice.data) {
            int p = (int)voice.pos;
            double f = voice.pos - p, a = voice.data[p] - 128, b = (p + 1 < voice.size ? voice.data[p + 1] : 128) - 128;
            fx = (a + (b - a) * f) * 256;
            voice.pos += (double)voice.hz / RATE;
            if (voice.pos >= voice.size) { free(voice.data); voice.data = NULL; }
        }
        for (int s = 0; s < 2; s++) {
            double v = fm[s] * 2 * audio_music / 100. + fx * audio_effects / 100.;
            out[s] = v > 32767 ? 32767 : v < -32768 ? -32768 : (s16)v;
        }
        now += 1.0 / RATE;
    }
}
