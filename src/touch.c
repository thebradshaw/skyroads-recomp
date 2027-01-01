// Controls for fingers. On a road the left thumb steers on a stick and the right
// one jumps, anywhere on its half of the screen. In the original's menus a tap
// chooses what is under it, by pressing the keys that lead there.
#include "touch.h"
#include "launcher.h"
#include "settings.h"

enum { NOTHING, STEER, JUMP, KEY, VIEW, TAP };
typedef struct { SDL_FingerID id; int part; float x, y; u8 code; } Finger;      // x and y in units
enum { FINGERS = 10, ENTER = 0x1C, ESCAPE = 0x01, SPACE = 0x39, PAUSE = 0x19, UP = 0x48, LEFT = 0x4B, RIGHT = 0x4D, DOWN = 0x50 };
static Finger fingers[FINGERS];
static int held[A_COUNT], shown = 1;
static float wide, high, inset_left, inset_right, base_x, base_y, knob_x, knob_y;   // the stick, and where it is pushed to

static float size(void) {
    static const float sizes[3] = {0.8f, 1, 1.25f};
    return sizes[SDL_clamp(cfg.touch_size, 0, 2)];
}
#define STICK (62 * size())
#define BUTTON (50 * size())

typedef struct { const char *name; Box box; int part; u8 code; } Pill;

// The small buttons on this screen.
static int pills(int screen, Pill *out) {
    float l = inset_left + 14, r = wide - inset_right - 14;
    int n = 0;
    if (screen == ON_ROAD) {
        out[n++] = (Pill){"Leave", {l, 12, 78, 38}, KEY, ESCAPE};
        if (host_paused()) return n;
        out[n++] = (Pill){"Pause", {r - 78, 12, 78, 38}, KEY, PAUSE};
        out[n++] = (Pill){"View", {r - 164, 12, 78, 38}, VIEW};
    } else if (screen != ON_INTRO && screen != ON_DEMO) {
        out[n++] = (Pill){"Back", {l, 12, 78, 38}, KEY, ESCAPE};
        if (screen == ON_ROADS) out[n++] = (Pill){"Play", {r - 92, high - 62, 92, 48}, KEY, ENTER};
    }
    return n;
}

void touch_insets(SDL_Window *window, SDL_Renderer *renderer, float *left, float *right) {
    SDL_Rect safe;
    int w, h, ow, oh;
    *left = *right = 0;
    if (!SDL_GetWindowSafeArea(window, &safe) || !SDL_GetWindowSize(window, &w, &h) || w < 1 || !SDL_GetRenderOutputSize(renderer, &ow, &oh)) return;
    float x0 = safe.x * (float)ow / w, x1 = (w - safe.x - safe.w) * (float)ow / w, y = 0, zero = 0, none = 0;
    ui_point(&x0, &y);
    ui_point(&x1, &y);
    ui_point(&zero, &none);
    *left = SDL_max(0, x0 - zero);
    *right = SDL_max(0, x1 - zero);
}

static void rest(void) {                        // where the stick is when nobody holds it
    base_x = inset_left + 34 + STICK;
    base_y = high - 26 - STICK;
    knob_x = knob_y = 0;
}

static void steer(float x, float y) {
    float dx = x - base_x, dy = y - base_y, far = SDL_sqrtf(dx * dx + dy * dy);
    if (far > STICK && !cfg.touch) {            // the stick comes along, so that turning back is quick
        base_x += dx * (1 - STICK / far);
        base_y += dy * (1 - STICK / far);
    }
    float k = far > STICK ? STICK / far : 1;
    knob_x = dx * k;
    knob_y = dy * k;
    // Changing the speed takes a clearer push, or steering would do it by accident.
    held[A_LEFT] = far > 12 && dx < -0.38f * far;
    held[A_RIGHT] = far > 12 && dx > 0.38f * far;
    held[A_UP] = far > 20 && dy < -0.5f * far;
    held[A_DOWN] = far > 20 && dy > 0.5f * far;
}

static void tap(u8 code) {
    int ext = code == UP || code == DOWN || code == LEFT || code == RIGHT;
    host_key(code, ext, 1);
    host_key(code, ext, 0);
}
static void taps(u8 code, int times) { while (times-- > 0) tap(code); }

// A tap in one of the original's menus; x and y in its own 320x200 pixels.
static void choose(int screen, float x, float y) {
    if (screen == ON_MAIN_MENU) {               // Start, Controls, Help
        if (x < 90 || x > 230 || y < 118) return;
        taps(UP, 2);
        taps(DOWN, y < 147 ? 0 : y < 165 ? 1 : 2);
        tap(ENTER);
    } else if (screen == ON_CONTROLS) {         // keyboard, joystick, mouse; sound, silence
        int i = y > 50 && y < 107 ? (x < 128 ? 0 : x < 203 ? 1 : 2) : y >= 107 && y < 155 ? (x < 165 ? 3 : 4) : -1;
        if (i < 0 || x < 30 || x > 300) return;
        taps(LEFT, 4);
        taps(RIGHT, i);
        tap(ENTER);
    } else if (screen == ON_HELP) tap(SPACE);   // the next page
    else if (screen == ON_ROADS) {              // two columns of five worlds with three roads each
        if (x < 0 || x >= 320) return;
        int world = SDL_clamp((int)((y - 2) / 39), 0, 4), road = SDL_clamp((int)((y - 12 - world * 39) / 9), 0, 2);
        int to = (x >= 160) * 15 + world * 3 + road, from = host_road_chosen();
        if (from < 0 || from > 29) return;
        if (to == from) { tap(ENTER); return; } // the first tap chooses, the second starts
        if (to / 15 != from / 15) tap(to / 15 ? RIGHT : LEFT);
        taps(to % 15 > from % 15 ? DOWN : UP, SDL_abs(to % 15 - from % 15));
    }
}

static void let_go(Finger *f) {
    if (f->part == STEER) { held[A_LEFT] = held[A_RIGHT] = held[A_UP] = held[A_DOWN] = 0; rest(); }
    if (f->part == KEY) host_key(f->code, 0, 0);
    f->part = NOTHING;
    held[A_JUMP] = 0;
    for (int i = 0; i < FINGERS; i++) held[A_JUMP] |= fingers[i].part == JUMP;
}

static void press(Finger *f, u8 code) {
    f->part = KEY;
    f->code = code;
    host_key(code, 0, 1);
}

static void put_down(Finger *f) {
    int screen = host_screen();
    Pill p[4];
    shown = 1;
    for (int i = pills(screen, p) - 1; i >= 0; i--) {
        Box b = p[i].box;
        if (f->x < b.x - 4 || f->x > b.x + b.w + 4 || f->y < b.y - 12 || f->y > b.y + b.h + 12) continue;
        if (p[i].part == VIEW) next_view();
        else press(f, p[i].code);
        return;
    }
    if (screen == ON_ROAD && host_paused()) press(f, PAUSE);
    else if (screen == ON_INTRO) press(f, ENTER);
    else if (screen == ON_DEMO) press(f, ESCAPE);
    else if (screen != ON_ROAD) f->part = TAP;          // it counts when the finger is lifted
    else if (f->x >= wide / 2) { f->part = JUMP; held[A_JUMP] = 1; }
    else {
        for (int i = 0; i < FINGERS; i++) if (fingers[i].part == STEER) return;
        f->part = STEER;
        if (!cfg.touch) { base_x = SDL_max(f->x, inset_left + STICK * 0.5f); base_y = SDL_min(f->y, high - STICK * 0.5f); }
        steer(f->x, f->y);
    }
}

int touch_event(const SDL_Event *e, SDL_Renderer *renderer, const SDL_FRect *picture) {
    if (e->type != SDL_EVENT_FINGER_DOWN && e->type != SDL_EVENT_FINGER_MOTION && e->type != SDL_EVENT_FINGER_UP && e->type != SDL_EVENT_FINGER_CANCELED) return 0;
    Finger *f = NULL;
    int w, h;
    SDL_GetRenderOutputSize(renderer, &w, &h);
    ui_begin_phone(renderer, &wide, &high);
    float px = e->tfinger.x * w, py = e->tfinger.y * h, x = px, y = py;
    ui_point(&x, &y);
    for (int i = 0; i < FINGERS; i++) if (fingers[i].part && fingers[i].id == e->tfinger.fingerID) f = &fingers[i];
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        if (f) let_go(f);
        for (int i = 0; i < FINGERS && !f; i++) if (!fingers[i].part) f = &fingers[i];
        if (!f) return 1;
        *f = (Finger){.id = e->tfinger.fingerID, .x = x, .y = y};
        put_down(f);
    } else if (f && e->type == SDL_EVENT_FINGER_MOTION) { if (f->part == STEER) steer(x, y); }
    else if (f) {
        int tapped = f->part == TAP && e->type == SDL_EVENT_FINGER_UP && SDL_fabsf(x - f->x) < 20 && SDL_fabsf(y - f->y) < 20;
        let_go(f);
        if (tapped) choose(host_screen(), (px - picture->x - picture->w / 2) / (picture->h / 240) + 160, (py - picture->y) / (picture->h / 200));
    }
    return 1;
}

void touch_start(void) {
    SDL_memset(fingers, 0, sizeof fingers);
    SDL_memset(held, 0, sizeof held);
    shown = !pad;
}

void touch_other_input(void) { shown = 0; }
int touch_held(int action) { return held[action]; }

// ---- Drawing -----------------------------------------------------------------

static const Color glass = {16, 18, 44, 135}, line = {214, 226, 255, 120}, lit = {196, 62, 206, 150}, ink = {238, 242, 255, 210};

static void circle(float x, float y, float r, Color inside) {
    Box b = {x - r, y - r, r * 2, r * 2};
    ui_box(b, r, inside);
    ui_ring(b, r, 2, line);
}

static void arrow(SDL_Renderer *renderer, float x, float y, int dx, int dy, int on) {
    float s = 11 * size(), p[3][2] = {{x + dx * s, y + dy * s}, {x - dx * s * 0.6f + dy * s, y - dy * s * 0.6f + dx * s}, {x - dx * s * 0.6f - dy * s, y - dy * s * 0.6f - dx * s}};
    SDL_Vertex v[3] = {0};
    for (int i = 0; i < 3; i++) {
        ui_pixels(&p[i][0], &p[i][1]);
        v[i].position = (SDL_FPoint){p[i][0], p[i][1]};
        v[i].color = (SDL_FColor){0.93f, 0.95f, 1, on ? 1 : 0.55f};
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer, NULL, v, 3, NULL, 0);
}

void touch_draw(SDL_Window *window, SDL_Renderer *renderer) {
    int screen = host_screen(), steering = 0;
    Pill p[4];
    if (!shown) return;
    ui_begin_phone(renderer, &wide, &high);
    touch_insets(window, renderer, &inset_left, &inset_right);
    for (int i = 0; i < FINGERS; i++) steering |= fingers[i].part == STEER;
    if (!steering) rest();
    if (screen == ON_ROAD && host_paused()) {
        Box b = {wide / 2 - 110, high / 2 - 26, 220, 52};
        ui_box(b, 26, (Color){16, 18, 44, 200});
        ui_ring(b, 26, 2, line);
        ui_text(BODY, 20, wide / 2, high / 2, 0.5f, ink, "Tap to go on");
    }
    for (int i = pills(screen, p) - 1; i >= 0; i--) {
        Box b = p[i].box;
        ui_box(b, b.h / 2, p[i].code == ENTER ? lit : glass);
        ui_ring(b, b.h / 2, 1.5f, line);
        ui_text(BODY, 16, b.x + b.w / 2, b.y + b.h / 2, 0.5f, ink, p[i].name);
    }
    if (screen != ON_ROAD || host_paused()) return;
    circle(base_x, base_y, STICK, glass);
    if (!cfg.touch) circle(base_x + knob_x, base_y + knob_y, STICK * 0.42f, steering ? lit : (Color){214, 226, 255, 60});
    float away = STICK * 0.7f;
    arrow(renderer, base_x - away, base_y, -1, 0, held[A_LEFT]);
    arrow(renderer, base_x + away, base_y, 1, 0, held[A_RIGHT]);
    arrow(renderer, base_x, base_y - away, 0, -1, held[A_UP]);
    arrow(renderer, base_x, base_y + away, 0, 1, held[A_DOWN]);
    float x = wide - inset_right - 34 - BUTTON, y = high - 34 - BUTTON;
    circle(x, y, BUTTON, held[A_JUMP] ? lit : glass);
    ui_text(BODY, 18 * size(), x, y, 0.5f, ink, "Jump");
}
