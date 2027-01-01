// Window, keyboard, gamepad and sound through SDL3.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "host.h"
#include "recomp.h"
#include "settings.h"
#include "view3d.h"
#include "title.h"
#include "levels.h"
#include "launcher.h"
#include "touch.h"
#include <stdarg.h>
#include <stdlib.h>

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static SDL_AudioStream *audio;
SDL_Gamepad *pad;
static int have_3d, closed;                 // closed: the player closed the window
int phone;

// ---- Keyboard: SDL scancodes to the set-1 codes a DOS keyboard sends ------

static u8 key_code(SDL_Scancode s, int *ext) {
    static const u8 main_keys[SDL_SCANCODE_COUNT] = {
        [SDL_SCANCODE_ESCAPE] = 0x01, [SDL_SCANCODE_1] = 0x02, [SDL_SCANCODE_2] = 0x03, [SDL_SCANCODE_3] = 0x04,
        [SDL_SCANCODE_4] = 0x05, [SDL_SCANCODE_5] = 0x06, [SDL_SCANCODE_6] = 0x07, [SDL_SCANCODE_7] = 0x08,
        [SDL_SCANCODE_8] = 0x09, [SDL_SCANCODE_9] = 0x0A, [SDL_SCANCODE_0] = 0x0B, [SDL_SCANCODE_MINUS] = 0x0C,
        [SDL_SCANCODE_EQUALS] = 0x0D, [SDL_SCANCODE_BACKSPACE] = 0x0E, [SDL_SCANCODE_TAB] = 0x0F, [SDL_SCANCODE_Q] = 0x10,
        [SDL_SCANCODE_W] = 0x11, [SDL_SCANCODE_E] = 0x12, [SDL_SCANCODE_R] = 0x13, [SDL_SCANCODE_T] = 0x14,
        [SDL_SCANCODE_Y] = 0x15, [SDL_SCANCODE_U] = 0x16, [SDL_SCANCODE_I] = 0x17, [SDL_SCANCODE_O] = 0x18,
        [SDL_SCANCODE_P] = 0x19, [SDL_SCANCODE_LEFTBRACKET] = 0x1A, [SDL_SCANCODE_RIGHTBRACKET] = 0x1B,
        [SDL_SCANCODE_RETURN] = 0x1C, [SDL_SCANCODE_LCTRL] = 0x1D, [SDL_SCANCODE_A] = 0x1E, [SDL_SCANCODE_S] = 0x1F,
        [SDL_SCANCODE_D] = 0x20, [SDL_SCANCODE_F] = 0x21, [SDL_SCANCODE_G] = 0x22, [SDL_SCANCODE_H] = 0x23,
        [SDL_SCANCODE_J] = 0x24, [SDL_SCANCODE_K] = 0x25, [SDL_SCANCODE_L] = 0x26, [SDL_SCANCODE_SEMICOLON] = 0x27,
        [SDL_SCANCODE_APOSTROPHE] = 0x28, [SDL_SCANCODE_GRAVE] = 0x29, [SDL_SCANCODE_LSHIFT] = 0x2A,
        [SDL_SCANCODE_BACKSLASH] = 0x2B, [SDL_SCANCODE_Z] = 0x2C, [SDL_SCANCODE_X] = 0x2D, [SDL_SCANCODE_C] = 0x2E,
        [SDL_SCANCODE_V] = 0x2F, [SDL_SCANCODE_B] = 0x30, [SDL_SCANCODE_N] = 0x31, [SDL_SCANCODE_M] = 0x32,
        [SDL_SCANCODE_COMMA] = 0x33, [SDL_SCANCODE_PERIOD] = 0x34, [SDL_SCANCODE_SLASH] = 0x35, [SDL_SCANCODE_RSHIFT] = 0x36,
        [SDL_SCANCODE_KP_MULTIPLY] = 0x37, [SDL_SCANCODE_LALT] = 0x38, [SDL_SCANCODE_SPACE] = 0x39,
        [SDL_SCANCODE_CAPSLOCK] = 0x3A, [SDL_SCANCODE_F1] = 0x3B, [SDL_SCANCODE_F2] = 0x3C, [SDL_SCANCODE_F3] = 0x3D,
        [SDL_SCANCODE_F4] = 0x3E, [SDL_SCANCODE_F5] = 0x3F, [SDL_SCANCODE_F6] = 0x40, [SDL_SCANCODE_F7] = 0x41,
        [SDL_SCANCODE_F8] = 0x42, [SDL_SCANCODE_F9] = 0x43, [SDL_SCANCODE_F10] = 0x44, [SDL_SCANCODE_KP_7] = 0x47,
        [SDL_SCANCODE_KP_8] = 0x48, [SDL_SCANCODE_KP_9] = 0x49, [SDL_SCANCODE_KP_MINUS] = 0x4A, [SDL_SCANCODE_KP_4] = 0x4B,
        [SDL_SCANCODE_KP_5] = 0x4C, [SDL_SCANCODE_KP_6] = 0x4D, [SDL_SCANCODE_KP_PLUS] = 0x4E, [SDL_SCANCODE_KP_1] = 0x4F,
        [SDL_SCANCODE_KP_2] = 0x50, [SDL_SCANCODE_KP_3] = 0x51, [SDL_SCANCODE_KP_0] = 0x52, [SDL_SCANCODE_KP_PERIOD] = 0x53,
    };
    static const u8 ext_keys[SDL_SCANCODE_COUNT] = {
        [SDL_SCANCODE_KP_ENTER] = 0x1C, [SDL_SCANCODE_RCTRL] = 0x1D, [SDL_SCANCODE_KP_DIVIDE] = 0x35,
        [SDL_SCANCODE_RALT] = 0x38, [SDL_SCANCODE_HOME] = 0x47, [SDL_SCANCODE_UP] = 0x48, [SDL_SCANCODE_PAGEUP] = 0x49,
        [SDL_SCANCODE_LEFT] = 0x4B, [SDL_SCANCODE_RIGHT] = 0x4D, [SDL_SCANCODE_END] = 0x4F, [SDL_SCANCODE_DOWN] = 0x50,
        [SDL_SCANCODE_PAGEDOWN] = 0x51, [SDL_SCANCODE_INSERT] = 0x52, [SDL_SCANCODE_DELETE] = 0x53,
    };
    *ext = ext_keys[s] != 0;
    return *ext ? ext_keys[s] : main_keys[s];
}

// ---- Actions: keys and buttons the player can choose ------------------------

// Each action presses the key the original game uses for it.
typedef struct { u8 code, ext; } DosKey;
#define ENTER {0x1C, 0}
#define ESCAPE {0x01, 0}
static const DosKey action_keys[A_COUNT] = {{0x4B, 1}, {0x4D, 1}, {0x48, 1}, {0x50, 1}, {0x39, 0}, ENTER, ESCAPE, {0x19, 0}};

// What a gamepad's buttons press on each screen. Only Start leaves a road and
// only Back leaves the game, so that nobody does it by accident.
enum { BUTTONS = A_COUNT - A_JUMP };
static const DosKey button_keys[][BUTTONS] = {      // jump, start, back, pause
    [ON_INTRO] = {ENTER, ENTER, ENTER, ENTER},
    [ON_MAIN_MENU] = {ENTER, ENTER, {0}, ESCAPE},
    [ON_CONTROLS] = {ENTER, ENTER, ESCAPE, ESCAPE},
    [ON_HELP] = {ENTER, ENTER, ESCAPE, ESCAPE},
    [ON_ROADS] = {ENTER, ENTER, ESCAPE, ESCAPE},
    [ON_ROAD] = {{0x39, 0}, ESCAPE, {0}, {0x19, 0}},
    [ON_DEMO] = {ESCAPE, ESCAPE, ESCAPE, ESCAPE},
};
static u8 action_down[A_COUNT], button_down[BUTTONS];
static DosKey button_held[BUTTONS];                 // the key it pressed; the screen may change before it is let go

static int pad_pressed(int b) {
    if (!pad || b < 0) return 0;
    if (b == 100) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000;
    if (b == 101) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000;
    return b < SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(pad, b);
}

static void read_actions(void) {
    const bool *keys = SDL_GetKeyboardState(NULL);
    int x = 0, y = 0, alt_enter = keys[SDL_SCANCODE_RETURN] && (SDL_GetModState() & SDL_KMOD_ALT);
    if (pad) {
        x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    }
    for (int i = 0; i < A_COUNT; i++) {
        int button = pad_pressed(cfg.pad[i][0]) || pad_pressed(cfg.pad[i][1]), on = i < A_JUMP && button, b = i - A_JUMP;
        if (button) touch_other_input();
        if (b >= 0 && button != button_down[b]) {
            button_down[b] = button;
            if (button) button_held[b] = button_keys[host_screen()][b];
            if (button_held[b].code) host_key(button_held[b].code, button_held[b].ext, button);
        }
        for (int k = 0; k < 2; k++) {
            int c = cfg.key[i][k];
            on |= c > 0 && c < SDL_SCANCODE_COUNT && keys[c];
        }
        on |= i == A_LEFT && x < -12000;
        on |= i == A_RIGHT && x > 12000;
        on |= i == A_UP && y < -16000;
        on |= i == A_DOWN && y > 16000;
        on |= i <= A_JUMP && touch_held(i);
        if (i == A_START && alt_enter) on = 0;
        if (on != action_down[i]) host_key(action_keys[i].code, action_keys[i].ext, action_down[i] = on);
    }
}

static int is_bound(SDL_Scancode s) {
    for (int i = 0; i < A_COUNT; i++) if (cfg.key[i][0] == (int)s || cfg.key[i][1] == (int)s) return 1;
    return 0;
}

static int is_bound_button(int b) {
    for (int i = 0; i < A_COUNT; i++) if (cfg.pad[i][0] == b || cfg.pad[i][1] == b) return 1;
    return 0;
}

// Keys without an action still reach the game, such as P for pause. The
// original's jump key doesn't, or a player who moved it would have two.
static void other_key(SDL_Scancode s, int down) {
    int ext;
    u8 c = key_code(s, &ext);
    if (!c || is_bound(s) || c == 0x39) return;
    host_key(c, ext, down);
}

// ---- Short messages over the picture ---------------------------------------

static char note[64];
static double note_until;

static void say(const char *name, const char *value) {
    SDL_snprintf(note, sizeof note, "%s: %s", name, value);
    note_until = plat_time() + 2;
}

static void toggle(const char *name, int *setting) {
    *setting = !*setting;
    say(name, *setting ? "on" : "off");
    settings_save();
}

void next_view(void) {
    static const char *const names[VIEW_COUNT] = {"chase", "cockpit", "classic in 3D", "original"};
    if (!have_3d) { say("View", "3D needs a newer graphics driver"); return; }
    cfg.view = (cfg.view + 1) % VIEW_COUNT;
    say("View", names[cfg.view]);
    settings_save();
}

static void next_pixels(void) {
    static const char *const names[PIXELS_COUNT] = {"as large as the original's", "half as large", "smooth"};
    cfg.pixels = (cfg.pixels + 1) % PIXELS_COUNT;
    say("Pixels in 3D", names[cfg.pixels]);
    settings_save();
}

static void next_ship(void) {
    static const char *const names[SHIP_COUNT] = {"redrawn from more sides", "the original's pictures"};
    cfg.ship = (cfg.ship + 1) % SHIP_COUNT;
    say("Ship in 3D", names[cfg.ship]);
    settings_save();
}

static void next_hud(void) {
    static const char *const names[HUD_COUNT] = {"automatic", "full", "only the dial", "none"};
    cfg.hud = (cfg.hud + 1) % HUD_COUNT;
    say("Dashboard in 3D", names[cfg.hud]);
    settings_save();
}

void full_screen(int on) {
    if (phone) return;                          // there it always fills the screen
    cfg.fullscreen = on;
    SDL_SetWindowFullscreen(window, on);
    settings_save();
}

static void hot_key(SDL_KeyboardEvent *k) {
    if (k->scancode == SDL_SCANCODE_F11 || (k->scancode == SDL_SCANCODE_RETURN && (k->mod & SDL_KMOD_ALT))) full_screen(!cfg.fullscreen);
    else if (!is_bound(k->scancode) && k->scancode == SDL_SCANCODE_F7) toggle("CRT look", &cfg.crt);
    else if (!is_bound(k->scancode) && k->scancode == SDL_SCANCODE_F5) next_view();
    else if (!is_bound(k->scancode) && k->scancode == SDL_SCANCODE_F6) toggle("Wide screen", &cfg.wide);
    else if (!is_bound(k->scancode) && k->scancode == SDL_SCANCODE_F8) next_pixels();
    else if (!is_bound(k->scancode) && k->scancode == SDL_SCANCODE_F9) next_ship();
    else if (!is_bound(k->scancode) && k->scancode == SDL_SCANCODE_F4) next_hud();
}

// ---- Picture ----------------------------------------------------------------

static SDL_Texture *sharp, *glow, *mask;      // for the CRT look
static int mask_w, mask_h;

static SDL_Texture *target(int w, int h) {
    SDL_Texture *t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return t;
}

// The glass bulges a little: screen position (-1 to 1) to picture position.
static void bulge(float x, float y, float *u, float *v) {
    *u = x * (1 + 0.022f * y * y);
    *v = y * (1 + 0.032f * x * x);
}

// Everything on the glass that never changes: scan lines, the coloured stripes
// of the shadow mask, darker corners. It is multiplied with the picture.
static int make_mask(int w, int h) {
    if (mask && mask_w == w && mask_h == h) return 1;
    if (mask) SDL_DestroyTexture(mask);
    mask = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    u32 *px = SDL_malloc((size_t)w * h * 4);
    if (!mask || !px) { SDL_free(px); return 0; }
    float lines = h / (float)SCREEN_H, depth = lines < 2 ? 0 : lines < 3 ? 0.30f : 0.50f;
    int stripe = h >= 1800 ? 2 : 1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float u, v;
            bulge((x + 0.5f) / w * 2 - 1, (y + 0.5f) / h * 2 - 1, &u, &v);
            float line = (v + 1) / 2 * SCREEN_H, wave = SDL_cosf((line - SDL_floorf(line) - 0.5f) * 2 * SDL_PI_F);
            float light = 1 - depth * (0.5f - 0.5f * wave);
            light *= 1 - 0.16f * (u * u * u * u + v * v * v * v);
            float ex = (1 - SDL_fabsf(u)) * w / 2, ey = (1 - SDL_fabsf(v)) * h / 2, r = h * 0.025f;
            float edge = ex < ey ? ex : ey;
            if (ex < r && ey < r) edge = r - SDL_sqrtf((r - ex) * (r - ex) + (r - ey) * (r - ey));
            light *= SDL_clamp(edge / (h / 400.f + 1), 0, 1);
            int c = x / stripe % 3;
            u32 out = 0;
            for (int i = 0; i < 3; i++) out = out << 8 | (u32)(255 * light * (h < 500 || i == c ? 1 : 0.82f));
            px[y * w + x] = out;
        }
    SDL_UpdateTexture(mask, NULL, px, w * 4);
    SDL_free(px);
    SDL_SetTextureBlendMode(mask, SDL_BLENDMODE_MOD);
    mask_w = w;
    mask_h = h;
    return 1;
}

static void curved(SDL_Texture *t, const SDL_FRect *dst, const SDL_FRect *part, float strength) {
    enum { N = 24 };
    static SDL_Vertex vx[(N + 1) * (N + 1)];
    static int index[N * N * 6];
    float tw, th;
    SDL_GetTextureSize(t, &tw, &th);
    int n = 0;
    for (int j = 0; j <= N; j++)
        for (int i = 0; i <= N; i++) {
            float u, v;
            bulge(i * 2.f / N - 1, j * 2.f / N - 1, &u, &v);
            SDL_Vertex *p = &vx[j * (N + 1) + i];
            p->position = (SDL_FPoint){dst->x + dst->w * i / N, dst->y + dst->h * j / N};
            p->tex_coord = (SDL_FPoint){(part->x + part->w * SDL_clamp((u + 1) / 2, 0, 1)) / tw, (part->y + part->h * SDL_clamp((v + 1) / 2, 0, 1)) / th};
            p->color = (SDL_FColor){strength, strength, strength, 1};
            if (i == N || j == N) continue;
            int a = j * (N + 1) + i, quad[6] = {a, a + 1, a + N + 1, a + 1, a + N + 2, a + N + 1};
            for (int k = 0; k < 6; k++) index[n++] = quad[k];
        }
    SDL_RenderGeometry(renderer, t, vx, (N + 1) * (N + 1), index, n);
}

static int draw_crt(SDL_Texture *picture, const SDL_FRect *dst, int smooth) {
    static int have_w;
    int w = (int)(SCREEN_H * 1.2f * dst->w / dst->h + 0.5f);      // wider for a wide picture
    if (w != have_w) {
        if (sharp) SDL_DestroyTexture(sharp);
        if (glow) SDL_DestroyTexture(glow);
        sharp = glow = NULL;
        have_w = w;
    }
    if (!sharp) sharp = target(w * 4, SCREEN_H * 4);
    if (!glow) glow = target(w / 4 + 1, SCREEN_H / 4);
    if (!sharp || !glow || !make_mask((int)dst->w, (int)dst->h)) return 0;
    SDL_FRect big = {0, 0, w * 4, SCREEN_H * 4}, small = {0, 0, w / 4.f, SCREEN_H / 4};
    SDL_SetTextureScaleMode(picture, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    SDL_SetRenderTarget(renderer, sharp);
    SDL_RenderTexture(renderer, picture, NULL, &big);
    SDL_SetRenderTarget(renderer, glow);
    SDL_SetTextureBlendMode(sharp, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(renderer, sharp, &big, &small);
    SDL_SetRenderTarget(renderer, NULL);
    curved(sharp, dst, &big, 1);
    SDL_SetTextureBlendMode(sharp, SDL_BLENDMODE_ADD);      // make up for the light the mask takes
    curved(sharp, dst, &big, 0.45f);
    SDL_RenderTexture(renderer, mask, NULL, dst);
    SDL_SetTextureBlendMode(glow, SDL_BLENDMODE_ADD);
    curved(glow, dst, &small, 0.16f);
    return 1;
}

static SDL_FRect largest(int ow, int oh, float ratio) {
    float w = ow, h = ow / ratio;
    if (h > oh) { h = oh; w = oh * ratio; }
    return (SDL_FRect){SDL_floorf((ow - w) / 2), SDL_floorf((oh - h) / 2), SDL_floorf(w), SDL_floorf(h)};
}

static SDL_Texture *title;

static int have_levels;                         // how wide the sides are that were made

static int levels_wide(const u8 *shown, const u32 *colours, int w, u32 *px) {
    static u8 picture[SCREEN_W * SCREEN_H], palette[768], stone[SCREEN_W * 2 * SCREEN_H];
    if (!host_levels_shown(picture, palette)) return 0;
    if (w != have_levels) levels_sides(picture, palette, w, stone);
    have_levels = w;
    for (int i = 0; i < w * SCREEN_H; i++) px[i] = colours[stone[i]];
    for (int y = 0; y < SCREEN_H; y++) for (int x = LEVELS_EDGE; x < SCREEN_W - LEVELS_EDGE; x++) px[y * w + (w - SCREEN_W) / 2 + x] = colours[shown[y * SCREEN_W + x]];
    return 1;
}

static SDL_Texture *draw_title(float shape) {         // or the choice of a road; NULL if neither is on the screen
    static u32 px[SCREEN_W * 2 * SCREEN_H], colours[256];
    static u8 shown[SCREEN_W * SCREEN_H];
    static Logo logo;
    static int have;
    int slides = host_logo_sliding(&logo), w = SDL_min((int)(SCREEN_H * 0.6f * shape + 0.5f) * 2, SCREEN_W * 2);
    host_shown(shown);
    host_colours(colours);
    if (!levels_wide(shown, colours, w, px) && !title_wide(shown, colours, slides ? &logo : NULL, w, px)) return NULL;
    if (title && w != have) { SDL_DestroyTexture(title); title = NULL; }
    if (!title) title = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, SCREEN_H);
    have = w;
    if (title) SDL_UpdateTexture(title, NULL, px, w * 4);
    return title;
}

static SDL_FRect game_at;                       // where the picture is, in the window's pixels

static void draw(void) {
    static u32 frame[SCREEN_W * SCREEN_H];
    int ow, oh;
    SDL_GetRenderOutputSize(renderer, &ow, &oh);
    // The original's 320x200 picture filled a 4:3 screen, so a pixel is 1.2 times as high as it is wide.
    SDL_FRect dst = largest(ow, oh, 4 / 3.f);
    SDL_Texture *picture = NULL;
    SDL_FRect wide = cfg.wide ? largest(ow, oh, SDL_clamp(ow / (float)oh, 4 / 3.f, 2.4f)) : dst;
    float shape = wide.w / wide.h;
    int smooth = 0;
    if (have_3d && cfg.view != VIEW_ORIGINAL) {
        int lines = cfg.pixels == PIXELS_FINE ? SCREEN_H * 2 : SCREEN_H;
        smooth = cfg.pixels == PIXELS_SMOOTH;
        if (smooth) picture = view3d_draw(cfg.view, (int)wide.w, (int)wide.h, shape, 1);
        else picture = view3d_draw(cfg.view, (int)(lines * 0.6f * shape + 0.5f) * 2, lines, shape, 0);
        if (picture) dst = wide;
    }
    if (!picture && cfg.wide && shape > 1.36f && (picture = draw_title(shape))) { dst = wide; smooth = 0; }
    if (!picture) {
        smooth = 0;
        host_picture(frame);
        SDL_UpdateTexture(texture, NULL, frame, SCREEN_W * 4);
        picture = texture;
    }
    game_at = dst;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (!cfg.crt || !draw_crt(picture, &dst, smooth)) {
        if (smooth || !SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_PIXELART)) SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_NEAREST);
        SDL_RenderTexture(renderer, picture, NULL, &dst);
    }
    if (phone) touch_draw(window, renderer);
    if (plat_time() < note_until) {
        float k = SDL_max(1, oh / 360);
        SDL_SetRenderScale(renderer, k, k);
        SDL_FRect box = {ow / k / 2 - SDL_strlen(note) * 4 - 8, oh / k - 34, SDL_strlen(note) * 8 + 16, 20};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderFillRect(renderer, &box);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, box.x + 8, box.y + 6, note);
        SDL_SetRenderScale(renderer, 1, 1);
    }
    SDL_RenderPresent(renderer);
}

// ---- Platform interface ----------------------------------------------------

// The game runs in its own thread. This one, which owns the window, shows the
// newest picture at the display's own pace.
static SDL_Mutex *video;

double plat_time(void) { return SDL_GetTicksNS() / 1e9; }
static SDL_ThreadID game_thread;
static SDL_AtomicInt asleep;                    // another app is in front of this one

// Nothing may be drawn then: Android has taken the graphics away, and what is made without them stays empty.
int away(void) {
    if (!SDL_GetAtomicInt(&asleep)) return 0;
    SDL_Delay(10);
    return 1;
}

void plat_wait(double until) {                  // the window's thread must go on: it is the one that hears of waking up
    while (SDL_GetAtomicInt(&asleep) && SDL_GetCurrentThreadID() == game_thread) SDL_Delay(20);
    double t = until - plat_time();
    if (t > 0) SDL_DelayPrecise((Uint64)(t * 1e9));
}
void plat_pump(void) {}
void plat_video_lock(void) { SDL_LockMutex(video); }
void plat_video_unlock(void) { SDL_UnlockMutex(video); }

int gamepad_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_JOYSTICK_ADDED && !SDL_IsGamepad(e->jdevice.which)) {
        const char *name = SDL_GetJoystickNameForID(e->jdevice.which);
        SDL_snprintf(note, sizeof note, "Can't use this controller: %.30s", name ? name : "unknown");
        note_until = plat_time() + 4;
        return 1;
    }
    if (e->type == SDL_EVENT_GAMEPAD_ADDED) {
        if (!pad) pad = SDL_OpenGamepad(e->gdevice.which);
        return 1;
    }
    if (e->type != SDL_EVENT_GAMEPAD_REMOVED) return 0;
    if (pad && SDL_GetGamepadID(pad) == e->gdevice.which) {
        SDL_CloseGamepad(pad);
        int n = 0;                              // maybe there is another one
        SDL_JoystickID *all = SDL_GetGamepads(&n);
        pad = n ? SDL_OpenGamepad(all[0]) : NULL;
        SDL_free(all);
    }
    return 1;
}

static double pause_until;                      // the game's pause key is held for a moment, or it would miss it

static void events(void) {
    SDL_Event e;
    if (pause_until && !SDL_GetAtomicInt(&asleep) && plat_time() > pause_until) { host_key(0x19, 0, 0); pause_until = 0; }
    while (SDL_PollEvent(&e)) if (!gamepad_event(&e) && !(phone && touch_event(&e, renderer, &game_at))) switch (e.type) {
        case SDL_EVENT_QUIT: closed = 1; host_quit(0); break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) break;
            if (e.key.scancode == SDL_SCANCODE_AC_BACK) { host_key(0x01, 0, 1); break; }        // Android's Back is Esc
            touch_other_input();
            hot_key(&e.key);
            other_key(e.key.scancode, 1);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: if (e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH && !is_bound_button(SDL_GAMEPAD_BUTTON_NORTH)) next_view(); break;
        case SDL_EVENT_KEY_UP:
            if (e.key.scancode == SDL_SCANCODE_AC_BACK) host_key(0x01, 0, 0);
            else other_key(e.key.scancode, 0);
            break;
        case SDL_EVENT_RENDER_TARGETS_RESET: case SDL_EVENT_RENDER_DEVICE_RESET:
            if (sharp) SDL_DestroyTexture(sharp);
            if (glow) SDL_DestroyTexture(glow);
            if (mask) SDL_DestroyTexture(mask);
            sharp = glow = mask = NULL;
            view3d_reset();
            ui_forget();
            if (title) SDL_DestroyTexture(title);
            title = NULL;
            break;
    }
    read_actions();
}

void plat_audio_lock(void) { if (audio) SDL_LockAudioStream(audio); }
void plat_audio_unlock(void) { if (audio) SDL_UnlockAudioStream(audio); }

static void SDLCALL feed(void *user, SDL_AudioStream *s, int need, int total) {
    (void)user; (void)total;
    s16 buf[512];
    while (need > 0) {                          // the stream is locked here
        audio_mix(buf, 256);
        SDL_PutAudioStreamData(s, buf, sizeof buf);
        need -= sizeof buf;
    }
}

#if !defined _WIN32 && !defined __ANDROID__     // on Windows the program file has the icon in all sizes
extern const unsigned char icon_png[];
extern const unsigned icon_png_size;

static void set_icon(void) {
    SDL_Surface *s = SDL_LoadPNG_IO(SDL_IOFromConstMem(icon_png, icon_png_size), true);
    if (s) SDL_SetWindowIcon(window, s);
    SDL_DestroySurface(s);
}
#endif

// On a phone the game rests while another app is in front, and a road waits in
// the game's own pause. SDL calls this before it stops the window's thread.
static bool SDLCALL app_events(void *unused, SDL_Event *e) {
    (void)unused;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        settings_save();
        SDL_SetAtomicInt(&asleep, 1);
        if (host_screen() == ON_ROAD && !host_paused()) { host_key(0x19, 0, 1); pause_until = 1e9; }
    } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        if (pause_until) pause_until = plat_time() + 0.3;
        SDL_SetAtomicInt(&asleep, 0);
    }
    return true;
}

void plat_init(const Options *o) {
    (void)o;
#ifdef __ANDROID__
    phone = 1;
#else
    phone = SDL_getenv("SKYROADS_PHONE") != NULL;       // to try it on a computer
#endif
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    if (!SDL_Init(SDL_INIT_VIDEO)) fatal("Could not start the display: %s", SDL_GetError());
    if (phone) {                                // a mouse is a finger; SDL forgets that if it is told before
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1");
    }
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    SDL_WindowFlags f = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, phone ? "opengles2" : "opengl");        // the 3D view needs it
    int w = 1280, h = 720;
    if (phone) {
        const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
        if (m) { w = m->w; h = m->h; }
        f |= SDL_WINDOW_FULLSCREEN;
        SDL_AddEventWatch(app_events, NULL);
    }
    if (!SDL_CreateWindowAndRenderer("SkyRoads", w, h, f, &window, &renderer)) {
        SDL_ResetHint(SDL_HINT_RENDER_DRIVER);
        if (!SDL_CreateWindowAndRenderer("SkyRoads", 960, 720, f, &window, &renderer))
            fatal("Could not open a window: %s", SDL_GetError());
    }
#if !defined _WIN32 && !defined __ANDROID__
    set_icon();
#endif
    have_3d = view3d_init(window, renderer);
    SDL_SetRenderVSync(renderer, 1);
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, SCREEN_W, SCREEN_H);
    video = SDL_CreateMutex();
    if (!texture || !video) fatal("Could not create the picture: %s", SDL_GetError());
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
}

static void start_audio(void) {                 // the program still runs without a sound device
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 48000};
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, NULL);
    if (!audio) SDL_Log("No sound: %s", SDL_GetError());
}

void plat_ready(void) { if (audio) SDL_ResumeAudioStreamDevice(audio); }

void plat_shutdown(void) {
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_Quit();
}

void fatal(const char *fmt, ...) {
    char msg[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(msg, sizeof msg, fmt, a);
    va_end(a);
    SDL_Log("%s", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SkyRoads", msg, window);
    SDL_Quit();
    exit(1);
}

static SDL_AtomicInt game_over;

static int SDLCALL run_game(void *options) {
    game_thread = SDL_GetCurrentThreadID();
    host_run(options);
    SDL_SetAtomicInt(&game_over, 1);
    return 0;
}

// Plays one game until the player leaves it or closes the window.
static void play(const char *save) {
    static int built;                           // both games are the same program
    char error[256], *own = NULL;
    Options o = {save};
    if (data_is_xmas()) {                       // the two would overwrite each other's progress
        if (SDL_asprintf(&own, "%s/xmas", save) < 0 || !SDL_CreateDirectory(own)) fatal("Could not create a folder for your progress: %s", SDL_GetError());
        o.save_dir = own;
    }
    if (!built && !recomp_build(error, sizeof error)) fatal("%s", error);
    built = 1;
    if (audio) SDL_PauseAudioStreamDevice(audio);       // until the game is ready
    touch_start();
    pause_until = 0;
    read_actions();                             // what chose the game may still be held down, and isn't meant for it
    host_reset();
    title_forget();
    have_levels = 0;
    SDL_SetAtomicInt(&game_over, 0);
    host_road_songs = cfg.songs;
    audio_music = cfg.music;
    audio_effects = cfg.effects;
    SDL_SetWindowTitle(window, data_is_xmas() ? "SkyRoads Xmas Special" : "SkyRoads");
    SDL_HideCursor();
    SDL_PropertiesID t = SDL_CreateProperties();
    SDL_SetPointerProperty(t, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)run_game);
    SDL_SetPointerProperty(t, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, &o);
    SDL_SetStringProperty(t, SDL_PROP_THREAD_CREATE_NAME_STRING, "game");
    SDL_SetNumberProperty(t, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 16 << 20);
    SDL_Thread *game = SDL_CreateThreadWithProperties(t);
    SDL_DestroyProperties(t);
    if (!game) fatal("Could not start the game: %s", SDL_GetError());
    // The display sets the pace, unless it is faster than the player wants or doesn't wait.
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    double wait = 1 / 250.0;
    if (cfg.fps && !(mode && mode->refresh_rate > 0 && mode->refresh_rate < cfg.fps * 1.05f)) wait = 1.0 / cfg.fps;
    for (double next = 0; !SDL_GetAtomicInt(&game_over);) {
        events();
        if (!away()) draw();
        next = SDL_max(next + wait, plat_time() - wait);
        plat_wait(next);
    }
    SDL_WaitThread(game, NULL);
    if (audio) SDL_PauseAudioStreamDevice(audio);
    SDL_ShowCursor();
    SDL_free(own);
}

int main(int argc, char **argv) {               // [ZIP or folder of a game, to go without the launcher] [folder for progress]
    const char *named = argc > 1 && argv[1][0] ? argv[1] : NULL;
    char *save = argc > 2 ? SDL_strdup(argv[2]) : SDL_GetPrefPath(NULL, "SkyRoadsRecomp");
    if (!save) fatal("Could not create a folder for your progress: %s", SDL_GetError());
    SDL_CreateDirectory(save);
    settings_load(save);
    plat_init(&(Options){save});
    start_audio();
    if (!phone) SDL_SetWindowFullscreen(window, cfg.fullscreen);
    if (named) {
        if (!data_set_source(named)) fatal("The game is not in %s, or it is not the freeware version that this program knows.", named);
        play(save);
    } else for (int game; !closed && (game = launcher_run(window, renderer, save, have_3d)) >= 0;) {
        if (!data_set_source(cfg.game[game])) continue;         // it was moved away meanwhile
        play(save);
        SDL_SetWindowTitle(window, "SkyRoads");
    }
    plat_shutdown();
    return 0;
}
