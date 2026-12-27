// The first screen of the program: the two games, settings, controls, the
// soundtrack and the games' files. It draws everything anew each frame. Mouse, keyboard and
// gamepad all move one "focus", which is remembered by the widget's number.
#include "launcher.h"
#include "music.h"
#include "pictures.h"
#include "settings.h"
#include <stdlib.h>

enum { SETTINGS, CONTROLS, SOUNDTRACK, FILES, PAGES };
enum { W_PLAY = 1, W_NAV = W_PLAY + 2, W_PAGE = 100, W_MAX = 400 };     // widget numbers; "Quit" comes after the pages
#define GEOMETRY(...) ((Box){__VA_ARGS__})

static const Color ink = {8, 12, 30, 255}, panel = {13, 13, 34, 232}, card = {214, 226, 255, 16}, card_lit = {214, 226, 255, 34}, bright = {214, 226, 255, 70};
static const Color text = {238, 242, 255, 255}, quiet = {176, 184, 214, 255}, faint = {130, 138, 172, 255};
static const Color blue = {104, 178, 255, 255}, purple = {196, 62, 206, 255}, off = {74, 78, 108, 255}, red = {255, 104, 100, 255}, green = {92, 212, 140, 255};
static const Color none = {0, 0, 0, 0};
static const char *const names[2] = {"SkyRoads", "Xmas Special"};

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *logo[2], *scene[2];
static const char *save_dir;
static int page, ready[2], has_3d;
static int chosen;                      // the game whose logo shows
static int result;                      // -2: stay
static double now;

static SDL_Texture *texture_of(Picture p, int first_line, int lines) {
    SDL_Surface *s = p.argb ? SDL_CreateSurfaceFrom(p.w, lines, SDL_PIXELFORMAT_ARGB8888, p.argb + first_line * p.w, p.w * 4) : NULL;
    SDL_Texture *t = s ? SDL_CreateTextureFromSurface(renderer, s) : NULL;
    SDL_DestroySurface(s);
    free(p.argb);
    if (t && !SDL_SetTextureScaleMode(t, SDL_SCALEMODE_PIXELART)) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
    return t;
}

// The logo of each game and one of its worlds, from the player's files.
static void load_pictures(void) {
    for (int i = 0; i < 2; i++) {
        if (logo[i]) SDL_DestroyTexture(logo[i]);
        if (scene[i]) SDL_DestroyTexture(scene[i]);
        logo[i] = scene[i] = NULL;
        if (!ready[i] || !data_set_source(cfg.game[i])) continue;
        Picture p = picture_read(data_open("INTRO.LZS"), 1, 1);
        logo[i] = texture_of(p, 0, p.h);
        p = picture_read(data_open(i ? "WORLD1.LZS" : "WORLD0.LZS"), 0, 0);
        logo[i] ? SDL_SetTextureBlendMode(logo[i], SDL_BLENDMODE_BLEND) : 0;
        scene[i] = texture_of(p, 0, p.h);
    }
}

// ---- Widgets ----------------------------------------------------------------

typedef struct { int id; Box box; } Spot;
static Spot spots[W_MAX], old_spots[W_MAX];
static int spot_count, old_count, focus = W_PLAY, pressed, keys_used = 1;     // keys_used: show the focus ring
static float mouse_x, mouse_y, glow[W_MAX], slide[W_MAX];

static int inside(Box b, float x, float y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

static float ease(float *v, float to) {
    *v += (to - *v) * 0.22f;
    if (SDL_fabsf(to - *v) < 0.004f) *v = to;
    return *v;
}

// Registers a widget. Returns 1 when it was chosen.
static int widget(int id, Box b) {
    if (spot_count < W_MAX) spots[spot_count++] = (Spot){id, b};
    ease(&glow[id], focus == id ? 1 : 0);
    return pressed == id;
}

static void ring(int id, Box b, float radius) {
    if (keys_used && focus == id) ui_ring(GEOMETRY(b.x - 3, b.y - 3, b.w + 6, b.h + 6), radius + 3, 2, text);
}

static int button(int id, Box b, const char *label, int strong) {
    int hit = widget(id, b);
    Color c = strong ? ui_mix(blue, (Color){160, 208, 255, 255}, glow[id]) : ui_mix(card_lit, bright, glow[id]);
    ui_box(b, 10, c);
    ui_text(BODY, 17, b.x + b.w / 2, b.y + b.h / 2, 0.5f, strong ? ink : text, label);
    ring(id, b, 10);
    return hit;
}

// Moves the focus to the nearest widget in a direction.
static void move(int dx, int dy) {
    const Spot *from = NULL;
    keys_used = 1;
    for (int i = 0; i < old_count; i++) if (old_spots[i].id == focus) from = &old_spots[i];
    if (!from) { if (old_count) focus = old_spots[0].id; return; }
    float best = 1e9f, fx = from->box.x + from->box.w / 2, fy = from->box.y + from->box.h / 2;
    int to = focus;
    for (int i = 0; i < old_count; i++) {
        Box b = old_spots[i].box, a = from->box;
        if (old_spots[i].id == focus) continue;
        float ahead = dx ? (b.x + b.w / 2 - fx) * dx : (b.y + b.h / 2 - fy) * dy;
        float gap = dx > 0 ? b.x - (a.x + a.w) : dx < 0 ? a.x - (b.x + b.w) : dy > 0 ? b.y - (a.y + a.h) : a.y - (b.y + b.h);
        if (ahead <= 0 || gap < -1) continue;
        // How far to the side: nothing if the two overlap.
        float side = dx ? SDL_max(0, SDL_max(b.y - (a.y + a.h), a.y - (b.y + b.h))) : SDL_max(0, SDL_max(b.x - (a.x + a.w), a.x - (b.x + b.w)));
        float line = dx ? SDL_fabsf(b.y + b.h / 2 - fy) : SDL_fabsf(b.x + b.w / 2 - fx);
        float cost = gap + side * 4 + line * 0.2f;
        if (cost < best) { best = cost; to = old_spots[i].id; }
    }
    focus = to;
}

// ---- Settings ---------------------------------------------------------------

typedef struct { const char *name; int value; } Choice;
static const Choice views[] = {{"Classic", VIEW_CLASSIC}, {"Chase", VIEW_CHASE}, {"Cockpit", VIEW_COCKPIT}, {"Original", VIEW_ORIGINAL}, {0}};
static const Choice dials[] = {{"Auto", HUD_AUTO}, {"Full", HUD_FULL}, {"Dial", HUD_DIAL}, {"None", HUD_NONE}, {0}};
static const Choice ships[] = {{"Redrawn", SHIP_REDRAWN}, {"Original", SHIP_ORIGINAL}, {0}};
static const Choice sizes[] = {{"Large", PIXELS_ORIGINAL}, {"Small", PIXELS_FINE}, {"Smooth", PIXELS_SMOOTH}, {0}};
static const Choice rates[] = {{"60", 60}, {"120", 120}, {"Display", 0}, {0}};
static const Choice volumes[] = {{"Off", 0}, {"25", 25}, {"50", 50}, {"75", 75}, {"100", 100}, {0}};
static const struct { const char *name, *what, *key; int *value; const Choice *choices; } settings[] = {
    {"View", NULL, "F5", &cfg.view, views},
    {"Dashboard in 3D", NULL, "F4", &cfg.hud, dials},
    {"Ship in 3D", NULL, "F9", &cfg.ship, ships},
    {"Pixels in 3D", NULL, "F8", &cfg.pixels, sizes},
    {"Wide screen", "Fill a wide screen in 3D, on the title and when choosing a road.", "F6", &cfg.wide},
    {"Full screen", "Fill the whole screen, here and in the game.", "F11", &cfg.fullscreen},
    {"CRT screen", "Curved glass, scan lines and a soft glow, like the monitors of 1993.", "F7", &cfg.crt},
    {"Frames per second", NULL, NULL, &cfg.fps, rates},
    {"Music", NULL, NULL, &cfg.music, volumes},
    {"Sound effects", NULL, NULL, &cfg.effects, volumes},
};

static void draw_switch(float x, float y, float t) {
    ui_box(GEOMETRY(x, y, 46, 25), 13, ui_mix(off, purple, t));
    ui_box(GEOMETRY(x + 3 + t * 21, y + 3, 19, 19), 10, (Color){255, 255, 255, 255});
}

static void change(int *value, int to) {
    if (value == &cfg.fullscreen) full_screen(to);
    else *value = to;
    audio_music = cfg.music;                // also what plays here
}

static void draw_settings(Box in) {
    enum { COUNT = sizeof settings / sizeof *settings };
    float w = (in.w - 16) / 2, h = (in.h - 4 * 12) / 5;
    for (int i = 0; i < COUNT; i++) {
        Box b = {in.x + i % 2 * (w + 16), in.y + i / 2 * (h + 12), w, h};
        int id = W_PAGE + i * 8, *value = settings[i].value, on = *value != 0, count = 0;
        const Choice *c = settings[i].choices;
        if (c) {
            ui_box(b, 12, card);
            while (c[count].name) count++;
            for (int k = 0; k < count; k++) {
                float bw = (b.w - 36 - (count - 1) * 6) / count;
                Box s = {b.x + 18 + k * (bw + 6), b.y + b.h - 46, bw, 32};
                if (widget(id + k, s)) change(value, c[k].value);
                int here = *value == c[k].value;
                float t = ease(&slide[id + k], here);
                ui_box(s, 8, ui_mix(ui_mix(card_lit, bright, glow[id + k]), purple, t));
                ui_text(BODY, 14.5f, s.x + s.w / 2, s.y + s.h / 2, 0.5f, text, c[k].name);
                ring(id + k, s, 8);
            }
        } else {
            if (widget(id, b)) { change(value, !on); on = !on; }
            float t = ease(&slide[id], on);
            ui_box(b, 12, ui_mix(card, card_lit, glow[id]));
            ui_paragraph(14.5f, b.x + 18, b.y + 43, b.w - 36, quiet, settings[i].what);
            draw_switch(b.x + b.w - 18 - 46, b.y + 14, t);
            ui_text(BODY, 14, b.x + b.w - 73, b.y + 26.5f, 1, on ? text : faint, on ? "On" : "Off");
            ring(id, b, 12);
        }
        ui_text(BODY, 20, b.x + 18, b.y + 26, 0, text, settings[i].name);
        if (!settings[i].key) continue;
        float kw = ui_text_width(BODY, 12, settings[i].key) + 12, nx = b.x + 18 + ui_text_width(BODY, 20, settings[i].name) + 10;
        ui_ring(GEOMETRY(nx, b.y + 17, kw, 18), 5, 1, (Color){214, 226, 255, 60});
        ui_text(BODY, 12, nx + kw / 2, b.y + 26, 0.5f, faint, settings[i].key);
    }
}

// ---- Controls ---------------------------------------------------------------

static const char *const action_names[A_COUNT] = {"Left", "Right", "Faster, up", "Slower, down", "Jump", "Choose, start", "Back", "Pause"};
static int listening = -1;              // action * 4 + column that waits for a key (0, 1) or a button (2, 3)

static const char *button_name(int b) {
    static const char *const labels[] = {"", "A", "B", "X", "Y", "Cross", "Circle", "Square", "Triangle"};
    static const char *const names[] = {"A", "B", "X", "Y", "Back", "Guide", "Start", "Left stick", "Right stick", "Left bumper",
        "Right bumper", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Misc", "Paddle 1", "Paddle 2", "Paddle 3", "Paddle 4", "Touchpad"};
    if (b == 100) return "Left trigger";
    if (b == 101) return "Right trigger";
    int l = pad && b >= 0 && b < 4 ? SDL_GetGamepadButtonLabel(pad, b) : 0;
    if (l > 0 && l < (int)SDL_arraysize(labels)) return labels[l];
    return b >= 0 && b < (int)SDL_arraysize(names) ? names[b] : "Button";
}

static const char *key_name(int k) {
    static const char *const arrows[] = {"Right arrow", "Left arrow", "Down arrow", "Up arrow"};
    const char *n = SDL_GetScancodeName(k);
    if (k >= SDL_SCANCODE_RIGHT && k <= SDL_SCANCODE_UP) return arrows[k - SDL_SCANCODE_RIGHT];
    return k == SDL_SCANCODE_RETURN ? "Enter" : k == SDL_SCANCODE_ESCAPE ? "Esc" : *n ? n : "Key";
}

// Gives the waiting place its new key or button, and takes that away from any other action.
static void bind(int is_pad, int code) {
    int action = listening / 4, column = listening % 4;
    int (*all)[2] = is_pad ? cfg.pad : cfg.key, empty = is_pad ? -1 : 0;
    if (is_pad != column / 2) return;
    for (int i = 0; i < A_COUNT; i++) for (int k = 0; k < 2; k++) if (all[i][k] == code) all[i][k] = empty;
    all[action][column % 2] = code;
    listening = -1;
}

static void clear_binding(void) {
    int column = listening % 4;
    (column / 2 ? cfg.pad : cfg.key)[listening / 4][column % 2] = column / 2 ? -1 : 0;
    listening = -1;
}

static void draw_controls(Box in) {
    float name_w = 118, w = (in.w - name_w - 3 * 8 - 12) / 4, row = 51;
    ui_text(BODY, 14.5f, in.x + name_w, in.y + 8, 0, faint, "Keyboard");
    ui_text(BODY, 14.5f, in.x + name_w + 2 * w + 20, in.y + 8, 0, faint, "Gamepad");
    for (int i = 0; i < A_COUNT; i++) {
        float y = in.y + 24 + i * row;
        ui_text(BODY, 17, in.x + 4, y + 22, 0, text, action_names[i]);
        for (int k = 0; k < 4; k++) {
            int id = W_PAGE + i * 4 + k, code = k < 2 ? cfg.key[i][k] : cfg.pad[i][k - 2], set = k < 2 ? code > 0 : code >= 0;
            Box b = {in.x + name_w + k * (w + 8) + (k > 1 ? 12 : 0), y, w, row - 7};
            if (widget(id, b)) listening = i * 4 + k;
            int waits = listening == i * 4 + k;
            ui_box(b, 8, waits ? blue : ui_mix(set ? card_lit : card, bright, glow[id]));
            const char *s = waits ? (k < 2 ? "Press a key" : "Press a button") : set ? (k < 2 ? key_name(code) : button_name(code)) : "+";
            ui_text(BODY, 15, b.x + b.w / 2, b.y + b.h / 2, 0.5f, waits ? ink : set ? text : faint, s);
            ring(id, b, 8);
        }
    }
    float y = in.y + 24 + A_COUNT * row + 8;
    char line[160];
    if (listening >= 0) SDL_strlcpy(line, "Delete leaves it empty. Click anywhere to cancel.", sizeof line);
    else if (pad) SDL_snprintf(line, sizeof line, "%.40s is connected. The left stick moves too.", SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "Gamepad");
    else SDL_strlcpy(line, "No gamepad is connected. Plug one in at any time.", sizeof line);
    ui_text(BODY, 14.5f, in.x + 4, y + 12, 0, quiet, line);
    ui_paragraph(14.5f, in.x + 4, y + 26, in.w - 200, faint, "On a gamepad, Jump also chooses in menus, Start leaves a road, and Pause leaves the game from its main menu.");
    if (button(W_PAGE + 40, GEOMETRY(in.x + in.w - 170, y, 170, 38), "Reset controls", 0)) settings_reset_controls();
}

// ---- Soundtrack -------------------------------------------------------------

static int song = -1;                   // the one that plays here
static double song_time, lengths[SONGS];

static void play_song(int n) {
    int game = ready[chosen] ? chosen : !chosen;            // both have the same songs
    song = n >= 0 && ready[game] && data_set_source(cfg.game[game]) && music_play(n) ? n : -1;
    if (song < 0) music_play(-1);
    song_time = now;
}

static void load_lengths(void) {
    int game = ready[chosen] ? chosen : !chosen;
    int there = ready[game] && data_set_source(cfg.game[game]);
    for (int i = 0; i < SONGS; i++) lengths[i] = there ? music_length(i) : 0;
}

static void clock_text(char *out, size_t n, double seconds) { SDL_snprintf(out, n, "%d:%02d", (int)seconds / 60, (int)seconds % 60); }

// A song to listen to. Those of the roads can be switched off.
static void draw_song(Box b, int n, const char *title) {
    int id = W_PAGE + n * 2, here = song == n, road = n - FIRST_ROAD_SONG, on = road < 0 || (cfg.songs >> road & 1);
    Box listen = {b.x, b.y, road < 0 ? b.w : b.w - 82, b.h}, change = {b.x + b.w - 74, b.y, 74, b.h};
    if (widget(id, listen)) play_song(here ? -1 : n);
    here = song == n;
    ui_box(listen, 10, ui_mix(here ? (Color){104, 178, 255, 46} : card, bright, glow[id] * 0.6f));
    if (here) ui_box(GEOMETRY(b.x + 18, b.y + b.h / 2 - 7, 14, 14), 2, blue);
    else ui_triangle(b.x + 25, b.y + b.h / 2, 17, 1, on ? blue : faint);
    ui_text(BODY, 17, b.x + 48, b.y + b.h / 2, 0, here ? blue : on ? text : faint, title);
    char time[40], all[16];
    clock_text(all, sizeof all, lengths[n]);
    if (here) {
        clock_text(time, sizeof time, SDL_fmod(now - song_time, SDL_max(lengths[n], 1)));
        SDL_snprintf(time + SDL_strlen(time), sizeof time - SDL_strlen(time), " / %s", all);
    } else SDL_strlcpy(time, lengths[n] > 0 ? all : "", sizeof time);
    ui_text(BODY, 14, listen.x + listen.w - 16, b.y + b.h / 2, 1, here ? text : faint, time);
    ring(id, listen, 10);
    if (road < 0) return;
    if (widget(id + 1, change)) { cfg.songs ^= 1 << road; on = !on; }
    ui_box(change, 10, ui_mix(card, card_lit, glow[id + 1]));
    draw_switch(change.x + 14, b.y + b.h / 2 - 12.5f, ease(&slide[id + 1], on));
    ring(id + 1, change, 10);
}

// The names under which collectors know the songs, Road 1 to Road 12, aren't in
// the order of the game's file. They were matched by the songs' lengths. 5 and
// 8 are equally long, and 6 and 11 nearly, so those follow the order around them.
static const u8 road_songs[ROAD_SONGS] = {4, 5, 6, 7, 8, 9, 10, 11, 0, 3, 1, 2};

static void draw_soundtrack(Box in) {
    float w = (in.w - 16) / 2, h = 48, y = in.y;
    draw_song(GEOMETRY(in.x, y, w, h), INTRO_SONG, "Intro");
    draw_song(GEOMETRY(in.x + w + 16, y, w, h), MENU_SONG, "Menu");
    y += h + 34;
    int count = 0;
    for (int i = 0; i < ROAD_SONGS; i++) count += cfg.songs >> i & 1;
    char line[100];
    if (count) SDL_snprintf(line, sizeof line, "%d of %d on. Each road plays one of them, picked at random.", count, ROAD_SONGS);
    else SDL_strlcpy(line, "All are off, so roads have no music.", sizeof line);
    ui_text(TITLE, 19, in.x, y, 0, text, "On the roads");
    ui_text(BODY, 14.5f, in.x + in.w, y, 1, quiet, line);
    y += 22;
    for (int i = 0; i < ROAD_SONGS; i++) {              // down the first column, then the second
        char title[24];
        SDL_snprintf(title, sizeof title, "Road %d", i + 1);
        draw_song(GEOMETRY(in.x + i / 6 * (w + 16), y + i % 6 * (h + 8), w, h), FIRST_ROAD_SONG + road_songs[i], title);
    }
    y += 6 * (h + 8) + 8;
    if (button(W_PAGE + 60, GEOMETRY(in.x, y, 150, 40), "Turn all on", 0)) cfg.songs = (1 << ROAD_SONGS) - 1;
    if (button(W_PAGE + 61, GEOMETRY(in.x + 162, y, 150, 40), "Turn all off", 0)) cfg.songs = 0;
    if (!ready[0] && !ready[1]) ui_text(BODY, 14.5f, in.x + in.w, y + 20, 1, quiet, "Add a game to hear its music.");
    else if (!cfg.music) ui_text(BODY, 14.5f, in.x + in.w, y + 20, 1, quiet, "The music volume is off in Settings.");
}

// ---- Game files -------------------------------------------------------------

// The system's file windows may answer from another thread, so the answer waits here.
static SDL_Mutex *answer_lock;
static char answer[1024];
static char message[256];
static int message_bad;

static void SDLCALL picked(void *user, const char *const *files, int filter) {
    (void)user; (void)filter;
    SDL_LockMutex(answer_lock);
    if (files && files[0]) SDL_strlcpy(answer, files[0], sizeof answer);
    else if (!files) SDL_strlcpy(answer, "?", sizeof answer);           // there is no such window here
    SDL_UnlockMutex(answer_lock);
}

static void say(int bad, const char *s) { message_bad = bad; SDL_strlcpy(message, s, sizeof message); }

enum { NOT_THE_GAME = -1, OTHER_VERSION = -2 };

static int which_game(const char *path) {       // 0 or 1, or one of the above
    if (data_set_source(path)) return data_is_xmas();
    return data_open("TREKDAT.LZS") ? OTHER_VERSION : NOT_THE_GAME;
}

static int is_zip(const char *path) { size_t n = SDL_strlen(path); return n > 4 && !SDL_strcasecmp(path + n - 4, ".zip"); }

// Remembers a copy of a game. A ZIP is copied to the save folder first if the
// player might tidy it away. Returns what which_game() does.
static int add_game(const char *path, int keep) {
    char own[1024];
    int game = which_game(path);
    if (game < 0) return game;
    if (keep && is_zip(path)) {
        SDL_snprintf(own, sizeof own, "%s/games", save_dir);
        SDL_CreateDirectory(own);
        SDL_snprintf(own, sizeof own, "%s/games/%s.zip", save_dir, game ? "xmas" : "skyroads");
        if (!SDL_strcmp(own, path) || SDL_CopyFile(path, own)) path = own;
    }
    SDL_strlcpy(cfg.game[game], path, sizeof cfg.game[game]);
    ready[game] = 1;
    return game;
}

static int downloads(char *out, size_t n) {
    const char *dir = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS), *home = dir ? NULL : SDL_GetUserFolder(SDL_FOLDER_HOME);
    if (!dir && !home) return 0;
    SDL_snprintf(out, n, "%s%s", dir ? dir : home, dir ? "" : "Downloads");
    SDL_PathInfo info;
    return SDL_GetPathInfo(out, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

// Looks for games that aren't there yet: ZIPs of about the right size, and only
// once they have stopped growing if they may still be downloading.
static int look_for_zips(const char *dir, int keep, int may_grow) {
    static struct { char name[256]; SDL_Time time; Uint64 size; int tried; } known[64];
    static int at;
    int count = 0, found = 0;
    char **list = SDL_GlobDirectory(dir, "*.zip", SDL_GLOB_CASEINSENSITIVE, &count);
    for (int i = 0; list && i < count && !(ready[0] && ready[1]); i++) {
        char path[1300];
        SDL_PathInfo info;
        SDL_snprintf(path, sizeof path, "%s/%s", dir, list[i]);
        if (SDL_strpbrk(list[i], "/\\") || !SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE || info.size < 400 << 10 || info.size > 8 << 20) continue;
        if (may_grow) {
            int k = 0;
            while (k < 64 && SDL_strcmp(known[k].name, list[i])) k++;
            if (k == 64) {
                k = at++ % 64;
                SDL_strlcpy(known[k].name, list[i], sizeof known[k].name);
                known[k].size = 0;
            }
            if (known[k].size != info.size || known[k].time != info.modify_time) {
                known[k].size = info.size;
                known[k].time = info.modify_time;
                known[k].tried = 0;
                continue;
            }
            if (known[k].tried) continue;
            known[k].tried = 1;
        }
        int game = which_game(path);
        if (game >= 0 && !ready[game]) found |= add_game(path, keep) >= 0;
    }
    SDL_free(list);
    return found;
}

static void try_folder(const char *dir) {
    int game = which_game(dir);
    if (game >= 0 && !ready[game]) add_game(dir, 0);
    look_for_zips(dir, 0, 0);
}

// The copies used last time, and otherwise any next to this program, in the
// current folder or among the player's downloads.
static void find_games(void) {
    char before[2][1024], dir[1100];
    const char *base = SDL_GetBasePath();
    SDL_memcpy(before, cfg.game, sizeof before);
    SDL_memset(cfg.game, 0, sizeof cfg.game);
    ready[0] = ready[1] = 0;
    for (int i = 0; i < 2; i++) if (before[i][0]) add_game(before[i], 0);
    const char *const places[] = {"", "game", "games"};
    for (int i = 0; base && i < 3; i++) {
        SDL_snprintf(dir, sizeof dir, "%s%s", base, places[i]);
        if (!i && *dir) dir[SDL_strlen(dir) - 1] = 0;           // it ends in a slash
        try_folder(dir);
    }
    try_folder(".");
    SDL_snprintf(dir, sizeof dir, "%s/games", save_dir);
    look_for_zips(dir, 0, 0);
    if (downloads(dir, sizeof dir)) look_for_zips(dir, 1, 0);
}

static void go(int to);

static void added(int game) {
    play_song(-1);
    char line[120];
    SDL_snprintf(line, sizeof line, ready[!game] ? "Both games are ready to play." : "%s is ready to play. You can add %s too.", names[game], names[!game]);
    say(0, line);
    load_pictures();
    settings_save();
    load_lengths();
    chosen = game;
    focus = W_PLAY + game;
}

// "Get the games" opens the makers' own page in the browser. The launcher then
// keeps an eye on the Downloads folder and adds the games when they arrive.
#define GAMES_PAGE "http://www.bluemoon.ee/history/skyroads/"
enum { WATCH_FOR = 30 * 60 };           // seconds
static double watch_until, watch_next;

static void get_games(void) {
    char dir[1024];
    if (!SDL_OpenURL(GAMES_PAGE)) { say(1, "The browser did not open. Get the ZIPs yourself, then drag them onto this window."); return; }
    if (!downloads(dir, sizeof dir)) { say(0, "Download the full games in your browser, then choose the ZIPs here."); return; }
    watch_until = now + WATCH_FOR;
    watch_next = 0;
    say(0, "Download the full games in your browser. They are added here when they arrive.");
}

static void watch(void) {
    char dir[1024];
    if (now >= watch_until || now < watch_next) return;
    watch_next = now + 1;
    int had = ready[0];
    if (downloads(dir, sizeof dir) && look_for_zips(dir, 1, 1)) {
        added(ready[0] && !had ? 0 : 1);
        if (ready[0] && ready[1]) SDL_RaiseWindow(window);
    }
    if (ready[0] && ready[1]) watch_until = 0;
}

// A folder with the files, a ZIP with them, or one of the files.
static void take_files(const char *path) {
    char dir[1024];
    SDL_PathInfo info;
    if (!SDL_strcmp(path, "?")) { say(1, "The file window did not open. Drag the ZIP or the folder onto this window instead."); return; }
    if (!SDL_GetPathInfo(path, &info)) { say(1, "That could not be opened."); return; }
    SDL_strlcpy(dir, path, sizeof dir);
    if (info.type != SDL_PATHTYPE_DIRECTORY && !is_zip(path)) {
        size_t n = SDL_strlen(dir);
        while (n && dir[n - 1] != '/' && dir[n - 1] != '\\') n--;
        dir[n ? n - 1 : 0] = 0;
    }
    int game = add_game(dir, 1);
    if (game >= 0) added(game);
    else {
        load_pictures();
        say(1, game == OTHER_VERSION ? "That is another version. This program needs the freeware version of the game." : "The game is not in there, or some of its files are missing.");
    }
}

static void draw_files(Box in) {
    float y = in.y, x = in.x;
    int all = ready[0] && ready[1];
    y += ui_paragraph(16, in.x, y, in.w, quiet, "This program plays your own copies of the original games. BlueMoon, who made them, offer both as downloads on their page. Get them there, or drag a ZIP or a folder that you already have onto this window.") + 18;
    if (button(W_PAGE + 3, GEOMETRY(x, y, 190, 48), "Get the games", !all)) get_games();
    if (button(W_PAGE, GEOMETRY(x + 204, y, 190, 48), "Choose a ZIP", 0)) {
        static const SDL_DialogFileFilter zips[] = {{"ZIP files", "zip"}, {"All files", "*"}};
        SDL_ShowOpenFileDialog(picked, NULL, window, zips, 2, NULL, false);
    }
    if (button(W_PAGE + 1, GEOMETRY(x + 408, y, 190, 48), "Choose a folder", 0)) SDL_ShowOpenFolderDialog(picked, NULL, window, NULL, false);
    y += 66;
    if (message[0]) {
        Box b = {in.x, y, in.w, 44};
        Color c = message_bad ? red : green;
        ui_box(b, 10, (Color){c.r, c.g, c.b, 40});
        ui_text(BODY, 15.5f, b.x + 16, b.y + b.h / 2, 0, ui_mix(c, text, 0.5f), message);
    }
    y += 60;
    for (int i = 0; i < 2; i++, y += 98) {
        Box b = {in.x, y, in.w, 86};
        ui_box(b, 12, card);
        ui_box(GEOMETRY(b.x + 18, b.y + 21, 10, 10), 5, ready[i] ? green : off);
        ui_text(BODY, 18, b.x + 42, b.y + 26, 0, text, names[i]);
        ui_text(BODY, 14.5f, b.x + b.w - 18, b.y + 26, 1, ready[i] ? green : faint, ready[i] ? "Ready" : "Not added yet");
        ui_paragraph(14, b.x + 42, b.y + 42, b.w - 60, quiet, ready[i] ? cfg.game[i] : "The full game, freeware version.");
    }
    ui_text(BODY, 14, in.x, in.y + in.h - 46, 0, faint, "Your progress and settings");
    ui_paragraph(14, in.x, in.y + in.h - 34, in.w - 190, quiet, save_dir);
    if (button(W_PAGE + 2, GEOMETRY(in.x + in.w - 170, in.y + in.h - 44, 170, 40), "Open folder", 0)) {
        char url[1200];
        SDL_snprintf(url, sizeof url, "file://%s%s", save_dir[0] == '/' ? "" : "/", save_dir);
        for (char *p = url; *p; p++) if (*p == '\\') *p = '/';
        if (!SDL_OpenURL(url)) say(1, "The folder could not be opened.");
    }
}

// ---- The screen -------------------------------------------------------------

static void go(int to) {
    page = to;
    listening = -1;
    if (focus >= W_PAGE) focus = W_NAV + to;
}

// A pixel of the original is 1.2 times as high as it is wide.
static void draw_logo(void) {
    int shown = logo[chosen] ? chosen : !chosen;
    if (!logo[shown]) { ui_text(TITLE, 62, 54, 82, 0, (Color){236, 60, 72, 255}, "SkyRoads"); return; }
    float w, h;
    SDL_GetTextureSize(logo[shown], &w, &h);
    SDL_FRect from = {38, 0, 258, h};           // nothing is left or right of that
    float x = 52, y = 26, x1 = x + 348, y1 = y + 348 / from.w * h * 1.2f;
    ui_pixels(&x, &y);
    ui_pixels(&x1, &y1);
    SDL_RenderTexture(renderer, logo[shown], &from, &(SDL_FRect){x, y, x1 - x, y1 - y});
}

static void draw_play(int i) {
    static const char *const about[2] = {"30 roads, 1993", "30 roads, 1994"};
    int id = W_PLAY + i;
    Box b = {56, 150 + i * 108, 340, 96};
    if (widget(id, b)) { if (ready[i]) result = i; else go(FILES); }
    if (focus == id) chosen = i;
    float t = glow[id];
    ui_box(GEOMETRY(b.x, b.y + 4, b.w, b.h), 6, (Color){0, 0, 0, 90});
    if (scene[i]) {                             // the part of the world's picture that has the most to see
        float x = b.x, y = b.y, x1 = b.x + b.w, y1 = b.y + b.h, high = 320 * (b.h / 1.2f) / b.w;
        ui_pixels(&x, &y);
        ui_pixels(&x1, &y1);
        u8 light = (u8)(120 + 100 * t);
        SDL_SetTextureColorMod(scene[i], light, light, light);
        SDL_RenderTexture(renderer, scene[i], &(SDL_FRect){0, i ? 40 : 24, 320, high}, &(SDL_FRect){x, y, x1 - x, y1 - y});
    } else ui_box(b, 0, ui_mix((Color){30, 32, 66, 240}, (Color){48, 52, 100, 240}, t));
    ui_box(GEOMETRY(b.x, b.y + b.h - 44, b.w, 44), 0, (Color){8, 8, 26, 190});
    if (ready[i]) ui_triangle(b.x + 25, b.y + b.h - 22, 20, 1, ui_mix(blue, text, t));
    ui_text(TITLE, 21, b.x + (ready[i] ? 46 : 16), b.y + b.h - 22, 0, ready[i] ? text : quiet, names[i]);
    ui_text(BODY, 14, b.x + b.w - 14, b.y + b.h - 21, 1, ready[i] ? quiet : blue, ready[i] ? about[i] : "Add its files");
    ui_ring(b, 0, focus == id ? 3 : 1, focus == id ? blue : (Color){214, 226, 255, 60});
}

static void draw(void) {
    static const char *const pages[PAGES + 1] = {"Settings", "Controls", "Soundtrack", "Game files", "Quit"};
    static void (*const draw_page[PAGES])(Box) = {draw_settings, draw_controls, draw_soundtrack, draw_files};
    int w, h;
    SDL_GetRenderOutputSize(renderer, &w, &h);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    backdrop_draw(renderer, w, h, now);
    ui_begin(renderer);
    spot_count = 0;

    draw_logo();
    for (int i = 0; i < 2; i++) draw_play(i);
    for (int i = 0; i <= PAGES; i++) {
        int id = W_NAV + i, here = i == page;
        Box n = {56, 382 + i * 54 + (i == PAGES ? 18 : 0), 340, 46};
        if (widget(id, n)) { if (i == PAGES) result = -1; else go(i); }
        ui_box(n, 10, ui_mix(here ? (Color){60, 66, 120, 200} : (Color){13, 13, 34, 205}, (Color){84, 92, 160, 220}, glow[id]));
        if (here) ui_box(GEOMETRY(n.x, n.y + 11, 4, 24), 2, blue);
        ui_text(BODY, 21, n.x + 20, n.y + n.h / 2, 0, here ? blue : text, pages[i]);
        if (i == SOUNDTRACK && song >= 0) ui_triangle(n.x + n.w - 24, n.y + n.h / 2, 12, 1, blue);
        if (i == FILES && !ready[0] && !ready[1]) ui_box(GEOMETRY(n.x + n.w - 28, n.y + 18, 10, 10), 5, red);
        ring(id, n, 10);
    }

    Box p = {452, 48, 772, 624};
    ui_box(p, 16, panel);
    ui_ring(p, 16, 1, (Color){214, 226, 255, 40});
    ui_text(TITLE, 29, p.x + 28, p.y + 42, 0, text, pages[page]);
    if (page == SETTINGS) ui_text(BODY, 14, p.x + p.w - 28, p.y + 44, 1, has_3d ? faint : red, has_3d ? "The keys also work while you play" : "The 3D views need a newer graphics driver");
    draw_page[page](GEOMETRY(p.x + 28, p.y + 76, p.w - 56, p.h - 104));

    SDL_memcpy(old_spots, spots, sizeof spots);
    old_count = spot_count;
    pressed = 0;
    SDL_RenderPresent(renderer);
}

// ---- Input ------------------------------------------------------------------

static void point(float x, float y) {
    if (SDL_fabsf(x - mouse_x) < 0.5f && SDL_fabsf(y - mouse_y) < 0.5f) return;
    mouse_x = x;
    mouse_y = y;
    keys_used = 0;
    for (int i = 0; i < old_count; i++) if (inside(old_spots[i].box, x, y)) focus = old_spots[i].id;
}

static void choose(void) { keys_used = 1; pressed = focus; }
static void step_back(void) { keys_used = 1; focus = focus >= W_PAGE ? W_NAV + page : W_PLAY + chosen; }

static void on_event(SDL_Event *e) {
    static int stick, trigger[2];
    if (e->type == SDL_EVENT_MOUSE_MOTION || e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) SDL_ConvertEventToRenderCoordinates(renderer, e);
    gamepad_event(e);
    switch (e->type) {
    case SDL_EVENT_QUIT: result = -1; break;
    case SDL_EVENT_MOUSE_MOTION: {
        float x = e->motion.x, y = e->motion.y;
        ui_point(&x, &y);
        point(x, y);
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        float x = e->button.x, y = e->button.y;
        ui_point(&x, &y);
        point(x, y);
        if (listening >= 0) { listening = -1; break; }
        if (e->button.button != SDL_BUTTON_LEFT) break;
        for (int i = 0; i < old_count; i++) if (inside(old_spots[i].box, x, y)) pressed = focus = old_spots[i].id;
        break;
    }
    case SDL_EVENT_KEY_DOWN: {
        SDL_Scancode k = e->key.scancode;
        if (listening >= 0) {
            if (e->key.repeat) break;
            if (k == SDL_SCANCODE_DELETE) clear_binding();
            else if (listening % 4 < 2) bind(0, k);
            else if (k == SDL_SCANCODE_ESCAPE) listening = -1;
            break;
        }
        if (k == SDL_SCANCODE_LEFT) move(-1, 0);
        if (k == SDL_SCANCODE_RIGHT) move(1, 0);
        if (k == SDL_SCANCODE_UP) move(0, -1);
        if (k == SDL_SCANCODE_DOWN) move(0, 1);
        if (e->key.repeat) break;
        if (k == SDL_SCANCODE_F11 || (k == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT))) { full_screen(!cfg.fullscreen); break; }
        if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER || k == SDL_SCANCODE_SPACE) choose();
        if (k == SDL_SCANCODE_ESCAPE) step_back();
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        int b = e->gbutton.button;
        if (listening >= 0) { if (listening % 4 >= 2) bind(1, b); break; }
        if (b == SDL_GAMEPAD_BUTTON_DPAD_LEFT) move(-1, 0);
        if (b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) move(1, 0);
        if (b == SDL_GAMEPAD_BUTTON_DPAD_UP) move(0, -1);
        if (b == SDL_GAMEPAD_BUTTON_DPAD_DOWN) move(0, 1);
        if (b == SDL_GAMEPAD_BUTTON_SOUTH) choose();
        if (b == SDL_GAMEPAD_BUTTON_EAST) step_back();
        if (b == SDL_GAMEPAD_BUTTON_START) { focus = W_PLAY + chosen; choose(); }
        if (b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) go((page + PAGES - 1) % PAGES);
        if (b == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) go((page + 1) % PAGES);
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        int a = e->gaxis.axis, v = e->gaxis.value;
        if (a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            int n = a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, on = v > 16000;
            if (on && !trigger[n] && listening >= 0 && listening % 4 >= 2) bind(1, 100 + n);
            trigger[n] = on;
        }
        if (a != SDL_GAMEPAD_AXIS_LEFTX && a != SDL_GAMEPAD_AXIS_LEFTY) break;
        int bit = a == SDL_GAMEPAD_AXIS_LEFTX ? 1 : 2, way = v > 20000 ? 1 : v < -20000 ? -1 : 0;
        if (!way && SDL_abs(v) < 12000) stick &= ~bit;
        if (way && !(stick & bit)) {
            stick |= bit;
            if (listening < 0) move(bit == 1 ? way : 0, bit == 2 ? way : 0);
        }
        break;
    }
    case SDL_EVENT_DROP_FILE: go(FILES); if (e->drop.data) take_files(e->drop.data); break;
    case SDL_EVENT_RENDER_TARGETS_RESET: case SDL_EVENT_RENDER_DEVICE_RESET: ui_forget(); backdrop_forget(); load_pictures(); break;
    }
}

int launcher_run(SDL_Window *w, SDL_Renderer *r, const char *save, int have_3d) {
    window = w;
    renderer = r;
    save_dir = save;
    has_3d = have_3d;
    if (!answer_lock) answer_lock = SDL_CreateMutex();
    find_games();
    page = ready[0] || ready[1] ? SETTINGS : FILES;
    chosen = cfg.last == 1;
    if (!ready[chosen] && ready[!chosen]) chosen = !chosen;
    focus = ready[chosen] ? W_PLAY + chosen : W_PAGE + 3;
    result = -2;
    pressed = 0;
    listening = -1;
    load_pictures();
    load_lengths();
    audio_music = cfg.music;
    play_song(-1);
    plat_ready();
    for (double next = 0; result == -2;) {
        now = plat_time();
        SDL_Event e;
        while (SDL_PollEvent(&e)) on_event(&e);
        char path[1024];
        SDL_LockMutex(answer_lock);
        SDL_strlcpy(path, answer, sizeof path);
        answer[0] = 0;
        SDL_UnlockMutex(answer_lock);
        if (path[0]) take_files(path);
        watch();
        music_run(now + 0.25);                  // ahead, in case a picture takes long
        draw();
        next = SDL_max(next + 1 / 125., now);           // in case the display does not set the pace
        plat_wait(next);
    }
    play_song(-1);
    if (result >= 0) cfg.last = result;
    settings_save();
    ui_forget();
    backdrop_forget();
    return result;
}
