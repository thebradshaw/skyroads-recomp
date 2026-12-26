// Runs the game with no window, on a simulated clock. Used by the tests.
// Script lines on standard input: "<seconds> down|up <scancode>",
// "<seconds> shot <file.ppm>", "<seconds> film <folder>" (a picture whenever it
// changes, "-" to stop), "<seconds> poke <offset>=<value>" (a word in the game's
// data segment), "<seconds> peek <offset>", "<seconds> dump <file>" (all memory)
// and "<seconds> quit".
#include "host.h"
#include "recomp.h"
#include <stdarg.h>
#include <stdlib.h>

static double now, next_at = -1, mixed;
static FILE *sound;                     // raw 48 kHz stereo, if asked for
static char verb[16], arg[256], film[256];

static void next_line(void) {
    char line[320];
    next_at = 1e18;
    while (fgets(line, sizeof line, stdin)) {
        double t;
        arg[0] = 0;
        if (sscanf(line, "%lf %15s %255s", &t, verb, arg) >= 2) { next_at = t; return; }
    }
}

static void save(const char *path, const u32 *px) {
    static u8 rgb[SCREEN_W * SCREEN_H * 3];
    FILE *f = fopen(path, "wb");
    if (!f) return;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { rgb[i * 3] = px[i] >> 16; rgb[i * 3 + 1] = px[i] >> 8; rgb[i * 3 + 2] = (u8)px[i]; }
    fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    fwrite(rgb, 1, sizeof rgb, f);
    fclose(f);
}

static void filming(void) {
    static u32 px[SCREEN_W * SCREEN_H], old[SCREEN_W * SCREEN_H];
    char path[320];
    host_picture(px);
    if (!memcmp(px, old, sizeof px)) return;
    memcpy(old, px, sizeof px);
    snprintf(path, sizeof path, "%s/%09.4f.ppm", film, now);
    save(path, px);
}

void plat_init(const Options *o) { (void)o; next_line(); }
double plat_time(void) { return now; }

static void mix(void) {
    for (; sound && mixed < now; mixed += 80.0 / RATE) {
        s16 buf[160];
        audio_mix(buf, 80);
        fwrite(buf, 2, 160, sound);
    }
}
void plat_ready(void) {}
void plat_audio_lock(void) {}
void plat_audio_unlock(void) {}

void plat_pump(void) {
    now += 2e-4;
    mix();
    if (film[0]) filming();
    while (now >= next_at) {
        if (!strcmp(verb, "quit")) { host_quit(0); next_at = 1e18; return; }
        if (!strcmp(verb, "shot")) { static u32 px[SCREEN_W * SCREEN_H]; host_picture(px); save(arg, px); }
        else if (!strcmp(verb, "film")) strcpy(film, strcmp(arg, "-") ? arg : "");
        else if (!strcmp(verb, "dump")) { FILE *f = fopen(arg, "wb"); if (f) { fwrite(mem, 1, MEM_SIZE, f); fclose(f); } }
        else if (!strcmp(verb, "peek")) fprintf(stderr, "%.4f peek %s %04x\n", now, arg, host_peek(strtol(arg, NULL, 0)));
        else if (!strcmp(verb, "poke")) {
            char *v;
            u16 at = strtol(arg, &v, 0);
            if (*v == '=') host_poke(at, strtol(v + 1, NULL, 0));
        } else { int c = strtol(arg, NULL, 0); host_key(c & 127, c >> 8 == 0xE0, !strcmp(verb, "down")); }
        next_line();
    }
}
void plat_video_lock(void) {}
void plat_video_unlock(void) {}
void plat_wait(double t) { if (t > now) now = t; }
void plat_shutdown(void) {}

void fatal(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    abort();
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s GAME_FOLDER_OR_ZIP SAVE_FOLDER [SOUND.raw] < script\n", argv[0]); return 2; }
    Options o = {argv[2]};
    if (!data_set_source(argv[1])) fatal("No SkyRoads that this program knows in %s", argv[1]);
    if (argc > 3) sound = fopen(argv[3], "wb");
    plat_init(&o);
    char error[256];
    if (!recomp_build(error, sizeof error)) fatal("%s", error);
    host_run(&o);
    fprintf(stderr, "exit after %.2f simulated seconds\n", now);
    if (sound) fclose(sound);
    return 0;
}
