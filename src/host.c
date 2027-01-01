// Stands in for DOS, the BIOS and the hardware of a 1993 PC: a VGA card, the
// timer, the keyboard and the ports of the sound cards.
#include "host.h"
#include "recomp.h"
#include "../third_party/font8x8/font8x8_basic.h"
#include <ctype.h>
#include <setjmp.h>
#ifdef _WIN32       // jump out of the game's code without looking for exception handlers in it
#undef setjmp
#define setjmp(buffer) _setjmp(buffer, NULL)
#endif
#include <stdlib.h>

Regs R;
Seg S_es, S_cs, S_ss, S_ds, S_fs, S_gs;
u16 R_ip, R_cs;
int cf, of, df, fuel;
u32 zr;
s32 sg;
u8 mem[MEM_SIZE];

static Options opt;
static jmp_buf quit_jmp;
static int quit_code;
static volatile int quitting;

enum { FUEL = 20000, PSP = LOAD_SEG - 0x10, ENVIRONMENT = PSP - 0x10, MEM_END = 0xA000, DATA_SEG = LOAD_SEG + 0x66E, CLOCK = 0x160C };
enum { FONT = 0xFA6E, FONT_HIGH = 0xF000 };     // in segment F000, the 8x8 letters of the card (codes 128 and up are blank)
#define PIT_HZ 1193182.0

u16 host_peek(u16 at) { return r16(DATA_SEG * 16, at); }
void host_poke(u16 at, u16 value) { w16(DATA_SEG * 16, at, value); }

// ---- Control flow ----------------------------------------------------------

void host_quit(int code) { quitting = 1; quit_code = code; }
int host_quitting(void) { return quitting; }

void bad_code(int off) { fatal("Untranslated code reached at %04x", off); }
void divide_error(void) { fatal("Division error in the game code"); }

void dispatch(u16 off) {
    int lo = 0, hi = game_func_count;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (game_funcs[m].off < off) lo = m + 1;
        else hi = m;
    }
    if (lo == game_func_count || game_funcs[lo].off != off) fatal("Jump to unknown code %04x", off);
    game_funcs[lo].fn();
}

// A ret that doesn't go back to its caller is really a jump. Follow it until
// something does return to the caller.
void redirect(u16 want) {
    while (R_ip != want) dispatch(R_ip);
}

static void interrupt(int n) {              // calls the game's handler, if it has one
    u16 off = mem[n * 4] | mem[n * 4 + 1] << 8, seg = mem[n * 4 + 2] | mem[n * 4 + 3] << 8;
    if (seg != LOAD_SEG) return;
    Regs r = R;
    Seg e = S_es, s = S_ss, d = S_ds, f = S_fs, g = S_gs;
    u16 ip = R_ip, cs = R_cs;
    int c = cf, o = of, dd = df;
    u32 z = zr;
    s32 sn = sg;
    push16(getflags());
    push16(LOAD_SEG);
    push16(0);
    dispatch(off);
    R = r; S_es = e; S_ss = s; S_ds = d; S_fs = f; S_gs = g;
    R_ip = ip; R_cs = cs; cf = c; of = o; df = dd; zr = z; sg = sn;
}

// ---- VGA -------------------------------------------------------------------

// Mode 13h: one byte per pixel. The game also has a mode for EGA cards, which
// it doesn't choose here.
static u8 screen[0x10000], dac[768];
static int dac_w, dac_r, graphics, dirty = 1;

u8 vga_read(u16 a) { return screen[a]; }
void vga_write(u16 a, u8 v) { screen[a] = v; dirty = 1; }

// What the window shows, copied when the game waits.
static u8 shown[SCREEN_W * SCREEN_H], shown_dac[768];

static void present(void) {
    if (!dirty) return;
    dirty = 0;
    plat_video_lock();
    memcpy(shown, screen, sizeof shown);
    memcpy(shown_dac, dac, sizeof dac);
    plat_video_unlock();
}

static void palette(u32 *out) {
    for (int i = 0; i < 256; i++) {
        out[i] = 0xFF;
        for (int k = 0; k < 3; k++) out[i] = out[i] << 8 | (shown_dac[i * 3 + k] << 2 | shown_dac[i * 3 + k] >> 4);
    }
}

void host_colours(u32 *out) {
    plat_video_lock();
    palette(out);
    plat_video_unlock();
}

void host_picture(u32 *out) {
    u32 pal[256];
    plat_video_lock();
    palette(pal);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) out[i] = pal[shown[i]];
    plat_video_unlock();
}

// ---- Time and input --------------------------------------------------------

typedef struct { u8 code, ext, down; } Key;
static Key keys[64];
static _Atomic unsigned key_head, key_tail;     // filled by the window's thread, emptied by the game's
static u8 port60;

void host_key(u8 code, int ext, int down) {
    if (key_head - key_tail >= 64) return;
    keys[key_head % 64] = (Key){code, ext, down};
    key_head++;
}

static struct { u32 divisor; u16 latch; int high, high_out; double extra; } pit = {.divisor = 0x10000};
static double next_tick;                    // when the timer interrupts next
static int in_tick;                         // then the time is next_tick, however late it runs

static double now(void) { return in_tick ? next_tick : plat_time(); }

// In its menus the game asks DOS for keys. DOS gives a letter, or 0 and then the
// key's own code for keys without one.
static u8 typed[32];
static unsigned typed_head, typed_tail;

static void type_key(u8 code) {
    static const char letters[] = "\0\0331234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
    u8 c = code < sizeof letters - 1 ? letters[code] : 0;
    int special = code >= 0x3B && code <= 0x53;
    if ((!c && !special) || typed_head - typed_tail > sizeof typed - 2) return;
    typed[typed_head++ % sizeof typed] = c;
    if (!c) typed[typed_head++ % sizeof typed] = code;
}

static int delivering;

static void deliver_keys(void) {
    if (delivering) return;
    delivering = 1;
    while (key_tail != key_head) {
        Key k = keys[key_tail % 64];
        key_tail++;
        if (mem[9 * 4 + 2] + mem[9 * 4 + 3] == 0) { if (k.down) type_key(k.code); continue; }     // the game isn't listening itself
        if (k.ext) { port60 = 0xE0; interrupt(9); }
        port60 = k.code | (k.down ? 0 : 0x80);
        interrupt(9);
    }
    delivering = 0;
}

static void note_screen(void);

static void service(void) {
    fuel = FUEL;
    if (quitting) longjmp(quit_jmp, 1);
    if (in_tick) return;
    note_screen();
    plat_pump();
    deliver_keys();
    double t = plat_time();
    if (t - next_tick > 0.25) next_tick = t;            // the computer was asleep: don't rush through the lost time
    while (next_tick <= t) {
        in_tick = 1;
        interrupt(8);
        in_tick = 0;
        next_tick += pit.divisor / PIT_HZ;
    }
}

// Reached after many backward jumps with no other service call: the jump at
// `from` probably waits for something. patches.c should make it sleep.
void host_poll(int from) {
    if (getenv("SKYROADS_POLLS")) fprintf(stderr, "busy at %04x\n", from);
    service();
}

void host_idle(void) {
    present();
    plat_wait(next_tick);
    service();
}

void host_clock(void) {
    static u16 last;
    u16 clock = host_peek(CLOCK);
    if (clock == last) host_idle();
    last = clock;
}

// ---- Where the game is ------------------------------------------------------

static _Atomic int at_screen;               // read by the window's thread
static int menu = ON_INTRO;

int host_screen(void) { return at_screen; }
void host_menu(int which) { menu = ON_MAIN_MENU + which; }
int host_road_chosen(void) { return host_peek(0x933E); }

static _Atomic double last_paused = -1;
void host_pause(void) { last_paused = plat_time(); host_idle(); }
int host_paused(void) { return plat_time() - last_paused < 0.1; }

static void note_screen(void) {             // the game only listens to the keyboard itself while flying
    if (!(mem[9 * 4 + 2] | mem[9 * 4 + 3])) at_screen = menu;
    else at_screen = host_peek(0x9602) == 3 ? ON_DEMO : ON_ROAD;
}

// ---- Roads for the 3D view ----------------------------------------------------

enum { FIRST_DASH_COLOUR = 97, FIRST_SCENE_COLOUR = 143, TEXT_COLOUR = 99, COLOURS = 0x41D0, CELLS = 0x1638, SHADOW = 0x065E, STEP_TICKS = 5 };
static Road road;                           // these three are handed over under the video lock
static Step before, latest;
static int roads;
static u8 dash_top[SCREEN_W];              // where the dashboard begins in each column

static Step read_step(void) {
    Step s = {.time = next_tick - pit.divisor / PIT_HZ};
    s.z = host_peek(0x962A) + host_peek(0x9628) / 65536.0;
    s.x = (host_peek(0xAF2C) - 0x8000) / 128.f;
    s.y = (host_peek(0xAF3C) - 0x2800) / 128.f;
    s.speed = host_peek(0x54B8) / (float)0x2AAA;
    s.fuel = host_peek(0x54A0) / 30000.f;
    s.air = host_peek(0xB14C) / 30000.f;
    s.state = host_peek(0x457C);
    s.burst = host_peek(0x4578);
    s.picture = host_peek(0x0E30);
    s.jump_help = host_peek(0x4568) != 0;
    return s;
}

void host_road(int event) {
    static int finished;
    plat_video_lock();
    if (event == ROAD_READY) {
        finished = 0;
        road.id = ++roads;
        road.length = host_peek(0x41CE);
        if (road.length > ROAD_ROWS) road.length = ROAD_ROWS;
        road.gravity = (host_peek(0x456E) - 3) * 100;
        for (int i = 0; i < ROAD_ROWS * ROAD_COLUMNS; i++) road.cells[i / ROAD_COLUMNS][i % ROAD_COLUMNS] = i / ROAD_COLUMNS < road.length ? host_peek(CELLS + i * 2) : 0;
        for (int i = 0; i < 768; i++) { u8 v = r8(DATA_SEG * 16, COLOURS + i); road.colours[i / 3][i % 3] = v << 2 | v >> 4; }
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) road.scene[i / SCREEN_W][i % SCREEN_W] = r8(host_peek(0x517E) * 16, i);
        // The ship's pictures are stored column by column, and begin with the explosion.
        for (int f = 0; f < SHIP_PICTURES; f++) for (int x = 0; x < SHIP_WIDE; x++) for (int y = 0; y < SHIP_HIGH; y++)
            road.ship[f][y][x] = r8(host_peek(0xAF46) * 16, (u16)(host_peek(0xAF44) + f * 720 + x * SHIP_HIGH + y));
        for (int i = 0; i < (int)sizeof road.shadow; i++) (&road.shadow[0][0][0])[i] = r8(DATA_SEG * 16, SHADOW + i);
        for (int x = 0; x < SCREEN_W; x++) {
            int y = 100;
            while (y < SCREEN_H && (road.scene[y][x] < FIRST_DASH_COLOUR || road.scene[y][x] >= FIRST_SCENE_COLOUR)) y++;
            dash_top[x] = y;
        }
        before = latest = (Step){.time = now(), .z = 3, .fuel = 1, .air = 1};
    } else if (event == ROAD_LEFT) road.id = 0;
    else if (event == ROAD_FINISHED) finished = 1;
    else if (road.id) {
        Step s = read_step();
        if (finished) { s.finished = finished++; s.y = latest.y; }  // the game drops the ship out of sight
        before = latest;
        latest = s;
        if (latest.z < before.z) before = latest;
    }
    plat_video_unlock();
}

int host_road_steps(Step *b, Step *l, float *light) {
    plat_video_lock();
    int id = road.id, now_sum = 0, full = 0;
    *b = before;
    *l = latest;
    for (int i = FIRST_SCENE_COLOUR; i < 252; i++)
        for (int k = 0; k < 3; k++) { now_sum += shown_dac[i * 3 + k]; full += road.colours[i][k] >> 2; }
    *light = full ? now_sum / (float)full : 1;
    if (*light > 1) *light = 1;
    plat_video_unlock();
    return id;
}

void host_road_info(Road *out) {
    plat_video_lock();
    *out = road;
    plat_video_unlock();
}

// ---- Songs ------------------------------------------------------------------

int host_road_songs = (1 << ROAD_SONGS) - 1;

u16 host_road_song(u16 drawn) {
    static int last = -1;
    int fit[ROAD_SONGS], n = 0;
    if (!(host_road_songs >> drawn & 1)) {
        for (int i = 0; i < ROAD_SONGS; i++) if (host_road_songs >> i & 1) fit[n++] = i;
        for (int i = 0; i < n && n > 1; i++) if (fit[i] == last) fit[i] = fit[--n];     // not the same twice in a row
        if (n) drawn = fit[host_peek(CLOCK) % n];
    }
    return last = drawn;
}

int host_no_song(int song) {                // the first two are for the intro and the menus
    if (song < 2 || host_road_songs) return 0;
    host_poke(0x0BC2, 0xFFFF);              // the song at hand, so that the menu starts its own again
    return 1;
}

// The title's logo and the choice of a road, for wide screens.
static Logo logo;
static double logo_time;
static int logo_slides, choosing;
static u8 levels[SCREEN_W * SCREEN_H], levels_palette[768];

static int local(int at) { return r16(S_ss.base, (u16)(R.bp + at)); }

void host_logo(int sliding) {
    plat_video_lock();
    if (sliding && !logo_slides) {
        int unseen = host_peek(0x9624) & 255, backdrop = host_peek(0xAF4A) & 255;     // colours below these aren't drawn, or show what is behind
        logo.first_colour = unseen > backdrop ? unseen : backdrop;
        logo.first = local(-0x20) / SCREEN_W;
        logo.lines = local(-0x1E);
        if (logo.lines > SCREEN_H - logo.first) logo.lines = SCREEN_H - logo.first;
        for (int i = 0; i < logo.lines * SCREEN_W; i++) logo.picture[i / SCREEN_W][i % SCREEN_W] = r8(host_peek(0x4522) * 16, i);
        logo_time = now();
    }
    logo_slides = sliding;
    plat_video_unlock();
}

int host_logo_sliding(Logo *out) {
    plat_video_lock();
    int on = logo_slides;
    if (on) {
        *out = logo;
        out->way = (float)(1 - (now() - logo_time) * 2);   // 18 steps of the clock
        if (out->way < 0) out->way = 0;
    }
    plat_video_unlock();
    return on;
}

void host_levels(int on) {
    plat_video_lock();
    if (on) {
        memcpy(levels, screen, sizeof levels);
        for (int i = 0; i < 768; i++) levels_palette[i] = r8(DATA_SEG * 16, 0x5182 + i);
    }
    choosing = on;
    plat_video_unlock();
}

int host_levels_shown(u8 *picture, u8 *palette) {
    plat_video_lock();
    int on = choosing;
    if (on) {
        memcpy(picture, levels, sizeof levels);
        memcpy(palette, levels_palette, sizeof levels_palette);
    }
    plat_video_unlock();
    return on;
}

void host_shown(u8 *out) {
    plat_video_lock();
    memcpy(out, shown, SCREEN_W * SCREEN_H);
    plat_video_unlock();
}

void host_dashboard(u32 *out) {
    plat_video_lock();
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        u8 behind = ((u8 *)road.scene)[i], c = shown[i];
        int part = i / SCREEN_W >= dash_top[i % SCREEN_W], words = c == TEXT_COLOUR && i < SEEN_THROUGH * SCREEN_W;
        const u8 *d = shown_dac + (part && c && c < 72 ? behind : c) * 3;    // the road is drawn over its edge
        out[i] = part || words ? 0xFF000000 | d[0] << 18 | d[1] << 10 | d[2] << 2 : 0;
    }
    plat_video_unlock();
}

// ---- Sound Blaster ---------------------------------------------------------

// Only what the game uses: the reset, and playing one block of memory by DMA.
enum { SB = 0x220 };
static struct { u8 command, args[2]; int left, hz, ready; } dsp = {.hz = 11111};
static struct { u8 page; u16 addr, count; int high; } dma;

static void sb_out(int port, u8 v) {
    if (port == 6) { dsp.ready = 1; dsp.left = 0; audio_sample(now(), NULL, 0, dsp.hz); return; }
    if (port != 0xC) return;
    if (!dsp.left) {
        dsp.command = v;
        dsp.left = v == 0x40 ? 1 : v == 0x14 ? 2 : 0;
        if (v == 0xD0) audio_sample(now(), NULL, 0, dsp.hz);
        return;
    }
    dsp.args[--dsp.left] = v;
    if (dsp.left) return;
    if (dsp.command == 0x40) { dsp.hz = 1000000 / (256 - v); return; }
    u32 from = dma.page << 16 | dma.addr, size = (dsp.args[1] | dsp.args[0] << 8) + 1u;
    if (size > dma.count + 1u) size = dma.count + 1u;
    if (from + size <= MEM_SIZE) audio_sample(now(), mem + from, size, dsp.hz);
}

static u8 sb_in(int port) {
    switch (port) {
    case 0xA: dsp.ready = 0; return 0xAA;
    case 0xC: return 0;                     // never busy
    case 0xE: return dsp.ready ? 0x80 : 0;
    }
    return 0xFF;
}

// ---- Ports -----------------------------------------------------------------

static u8 opl_reg, port61;

u8 port_in8(u16 p) {
    if (p >= SB && p < SB + 16) return sb_in(p - SB);
    switch (p) {
    case 0x40: {                            // reading takes a little time, or loops that wait here would never end
        if (!pit.high_out) {
            pit.extra += 1e-6;
            double t = (plat_time() + pit.extra) * PIT_HZ;
            pit.latch = (u16)(pit.divisor - 1 - (u64)t % pit.divisor);
        }
        pit.high_out = !pit.high_out;
        return pit.high_out ? (u8)pit.latch : pit.latch >> 8;
    }
    case 0x60: return port60;
    case 0x61: return port61;
    case 0x3C9: { u8 v = dac[dac_r]; dac_r = (dac_r + 1) % 768; return v; }
    case 0x3DA: {                           // vertical retrace, 70 times a second
        static double last;
        double t = plat_time() * 70, edge = (double)(u64)t;
        present();
        if (t - edge >= 0.05 && last == edge) plat_wait((edge + 1.001) / 70);
        last = edge;
        service();
        return t - edge < 0.05 ? 9 : 0;
    }
    case 0x201: return 0xF0;                // a joystick would be here; gamepads press keys instead
    }
    return p >= 0x210 && p < 0x270 ? 0xFF : 0;
}
u16 port_in16(u16 p) { return port_in8(p) | port_in8(p + 1) << 8; }

void port_out8(u16 p, u8 v) {
    if (p >= SB && p < SB + 16) { sb_out(p - SB, v); return; }
    switch (p) {
    case 0x02: if (dma.high) dma.addr = (dma.addr & 0xFF) | v << 8; else dma.addr = v; dma.high ^= 1; break;
    case 0x03: if (dma.high) dma.count = (dma.count & 0xFF) | v << 8; else dma.count = v; dma.high ^= 1; break;
    case 0x0C: dma.high = 0; break;
    case 0x83: dma.page = v & 15; break;
    case 0x40:
        if (!pit.high) pit.divisor = v;
        else { pit.divisor |= v << 8; if (!pit.divisor) pit.divisor = 0x10000; next_tick = now() + pit.divisor / PIT_HZ; }
        pit.high ^= 1;
        break;
    case 0x43: if (!(v & 0xC0)) pit.high = pit.high_out = 0; break;
    case 0x61: port61 = v; break;
    case 0x388: opl_reg = v; break;
    case 0x389: audio_opl(now(), opl_reg, v); break;
    case 0x3C7: dac_r = v * 3; break;
    case 0x3C8: dac_w = v * 3; break;
    case 0x3C9: dac[dac_w] = v & 63; dac_w = (dac_w + 1) % 768; dirty = 1; break;
    }
}
void port_out16(u16 p, u16 v) { port_out8(p, v); port_out8(p + 1, v >> 8); }

// ---- Memory for programs ----------------------------------------------------

typedef struct { u16 seg, size; } Block;    // in paragraphs, sorted
enum { BLOCKS = 1000 };
static Block blocks[BLOCKS];
static int block_count;

static u16 gap_after(int i) {               // free paragraphs behind a block
    return (i + 1 < block_count ? blocks[i + 1].seg : MEM_END) - blocks[i].seg - blocks[i].size;
}

static int block_at(u16 seg) {
    for (int i = 0; i < block_count; i++) if (blocks[i].seg == seg) return i;
    return -1;
}

static void memory_call(void) {
    int i = R.ah == 0x48 ? -1 : block_at(S_es.sel);
    u16 most = 0;
    cf = 0;
    if (R.ah == 0x48) {
        for (i = 0; i < block_count; i++) {
            u16 room = gap_after(i);
            if (room > most) most = room;
            if (room < R.bx || block_count == BLOCKS) continue;
            memmove(blocks + i + 2, blocks + i + 1, (block_count - i - 1) * sizeof *blocks);
            block_count++;
            blocks[i + 1] = (Block){blocks[i].seg + blocks[i].size, R.bx};
            R.ax = blocks[i + 1].seg;
            return;
        }
        R.ax = 8;
        R.bx = most;
        cf = 1;
    } else if (i < 0) { R.ax = 9; cf = 1; }
    else if (R.ah == 0x49) memmove(blocks + i, blocks + i + 1, (--block_count - i) * sizeof *blocks);
    else if (R.bx <= blocks[i].size + gap_after(i)) blocks[i].size = R.bx;
    else { R.ax = 8; R.bx = blocks[i].size + gap_after(i); cf = 1; }
}

// ---- Files -----------------------------------------------------------------

// A handle is either a file in the save folder or one of the game's own files.
typedef struct { FILE *f; const GameFile *g; u32 pos; } File;
static File files[32];

static int in_use(int h) { return h < 32 && (files[h].f || files[h].g); }

// Only the last part of any path is used, so nothing outside the save and game
// folders can be touched.
static void dos_name(u32 base, u16 off, char *out, size_t n) {
    size_t k = 0;
    for (u8 c; (c = r8(base, off)); off++) {
        if (c == '\\' || c == '/' || c == ':') k = 0;
        else if (k + 1 < n) out[k++] = toupper(c);
    }
    out[k] = 0;
    if (!strcmp(out, "..")) out[0] = 0;
}

static void dos_error(int code) { R.ax = code; cf = 1; }

static void dos_open(int create) {
    char name[64], path[1100];
    dos_name(S_ds.base, R.dx, name, sizeof name);
    if (!name[0]) { dos_error(2); return; }
    int h = 5;
    while (in_use(h)) h++;
    if (h == 32) { dos_error(4); return; }
    // The game's folder may hold somebody's old progress; the port keeps its own.
    int own = !strcmp(name, "SKYROADS.CFG");
    snprintf(path, sizeof path, "%s/%s", opt.save_dir, name);
    if (create) files[h].f = fopen(path, "wb+");
    else if (own) files[h].f = fopen(path, (R.al & 3) ? "rb+" : "rb");
    else files[h] = (File){.g = data_open(name)};
    if (!in_use(h)) { dos_error(2); return; }
    R.ax = h;
    cf = 0;
}

static void int21(void) {
    FILE *f = R.bx < 32 ? files[R.bx].f : NULL;
    const GameFile *g = R.bx < 32 ? files[R.bx].g : NULL;
    if (R.ah >= 0x48 && R.ah <= 0x4A) { memory_call(); return; }
    if (R.ah >= 0x30) cf = 0;
    switch (R.ah) {
    case 0x02: fputc(R.dl, stderr); break;
    case 0x07:
        while (typed_head == typed_tail) host_idle();
        R.al = typed[typed_tail++ % sizeof typed];
        break;
    case 0x09: for (u16 o = R.dx; r8(S_ds.base, o) != '$'; o++) fputc(r8(S_ds.base, o), stderr); break;
    case 0x0B: R.al = typed_head != typed_tail ? 0xFF : 0; break;
    case 0x30: R.ax = 0x0006; break;
    case 0x3C: dos_open(1); break;
    case 0x3D: dos_open(0); break;
    case 0x3E: if (f) fclose(f); if (f || g) files[R.bx] = (File){0}; break;
    case 0x3F: {
        u16 n = 0;
        if (g) {
            u32 *p = &files[R.bx].pos;
            for (; n < R.cx && *p < g->size; n++) w8(S_ds.base, R.dx + n, g->data[(*p)++]);
        } else if (f) for (int c; n < R.cx && (c = fgetc(f)) != EOF; n++) w8(S_ds.base, R.dx + n, c);
        else { dos_error(6); break; }
        R.ax = n;
        break;
    }
    case 0x40:
        if (!f) { dos_error(6); break; }
        for (u16 i = 0; i < R.cx; i++) fputc(r8(S_ds.base, R.dx + i), f);
        fflush(f);
        R.ax = R.cx;
        break;
    case 0x42: {
        u32 by = (u32)R.cx << 16 | R.dx, p;
        if (g) p = files[R.bx].pos = (R.al == 0 ? 0 : R.al == 1 ? files[R.bx].pos : g->size) + by;
        else if (f) { fseek(f, (s32)by, R.al == 0 ? SEEK_SET : R.al == 1 ? SEEK_CUR : SEEK_END); p = ftell(f); }
        else { dos_error(6); break; }
        R.ax = p;
        R.dx = p >> 16;
        break;
    }
    case 0x4C: host_quit(R.al); longjmp(quit_jmp, 1);
    default: fatal("DOS function %02x is not implemented", R.ah);
    }
}

// ---- Interrupts ------------------------------------------------------------

void host_int(int n) {
    switch (n) {
    case 0x10:
        if (R.ah == 0) {
            graphics = (R.al & 0x7F) == 0x13;
            memset(screen, 0, sizeof screen);
            if (!graphics) memset(dac, 0, sizeof dac);      // text mode: the game is about to end
            dirty = 1;
        } else if (R.ah == 0x12 && R.bl == 0x10) R.bx = 3;  // an EGA or better with all its memory
        else if (R.ax == 0x1130) { setseg(&S_es, 0xF000); R.bp = R.bh == 3 ? FONT : FONT_HIGH; R.cx = 8; }
        else if (R.ax == 0x1A00) { R.al = 0x1A; R.bx = 8; } // a VGA with a colour monitor
        break;
    case 0x21: int21(); break;
    case 0x33: if (R.ax == 0) R.ax = 0; else if (R.ax == 3) { R.bx = 0; R.cx = 320; R.dx = 100; } break;     // no mouse
    default: fatal("Interrupt %02x is not implemented", n);
    }
}

// ---- Start-up --------------------------------------------------------------

// The PC as it was switched on. The window's thread calls this while no game runs.
void host_reset(void) {
    memset(mem, 0, sizeof mem);
    memset(&R, 0, sizeof R);
    memset(screen, 0, sizeof screen);
    memset(dac, 0, sizeof dac);
    memset(shown, 0, sizeof shown);
    memset(shown_dac, 0, sizeof shown_dac);
    memset(files, 0, sizeof files);
    memset(&dsp, 0, sizeof dsp);
    memset(&dma, 0, sizeof dma);
    memset(&pit, 0, sizeof pit);
    dsp.hz = 11111;
    pit.divisor = 0x10000;
    dac_w = dac_r = graphics = in_tick = delivering = quitting = quit_code = 0;
    key_head = key_tail = typed_head = typed_tail = 0;
    port60 = port61 = opl_reg = 0;
    dirty = 1;
    at_screen = menu = ON_INTRO;
    road.id = logo_slides = choosing = 0;
    cf = of = df = 0;
}

void host_run(const Options *o) {
    opt = *o;
    memcpy(mem + LOAD_BASE, game_image.data, game_image.size);
    blocks[0] = (Block){PSP, MEM_END - PSP};
    block_count = 1;
    memcpy(mem + ENVIRONMENT * 16, "\0\0\1\0C:\\SKYROADS.EXE", 20);
    w16(PSP * 16, 0x02, MEM_END);
    w16(PSP * 16, 0x2C, ENVIRONMENT);
    mem[PSP * 16 + 0x81] = 13;                            // no arguments
    mem[0x449] = 3;                                       // BIOS: colour text, the screen's ports
    mem[0x463] = 0xD4;
    mem[0x464] = 0x03;

    for (int i = 0; i < 128 * 8; i++)
        for (int k = 0; k < 8; k++) mem[0xF0000 + FONT + i] |= (font8x8_basic[i / 8][i % 8] >> k & 1) << (7 - k);

    audio_init();
    plat_ready();
    setseg(&S_cs, LOAD_SEG);
    setseg(&S_ss, game_image.ss);
    setseg(&S_ds, PSP);
    setseg(&S_es, PSP);
    R.sp = game_image.sp;
    fuel = FUEL;
    next_tick = plat_time();
    if (!setjmp(quit_jmp)) dispatch(game_image.ip);
    for (int i = 0; i < 32; i++) if (files[i].f) fclose(files[i].f);
}
