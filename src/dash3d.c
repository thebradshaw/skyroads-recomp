// The dashboard as a 3D model. The shapes below are vectors, laid out so that
// every edge falls where the original's picture has it. The colours come from
// that picture, which is in the player's copy of the game: each part takes a
// smooth blend of the pixels that it covers.
#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>
#include "dash3d.h"

enum { MOST = 300000, MOST_LIVE = 40000, MOST_POINTS = 140, MOST_PARTS = 80, TOP = 125, LINES = SCREEN_H - TOP };
enum { FIRST_PLATE = 97, LETTER = 99, WINDOW = 101, SHINE = 102, LAMP = 104, LAMP_SHADED = 105, LETTER_SHADED = 106, LAST_PLATE = 142 };
static const float DIAL_X = 162.5f, DIAL_Y = 168.5f, HIGH = 1.2f, FOLD = 0.0174532925f;

typedef struct { float x, y; } P;
typedef struct {
    P at[MOST_POINTS];
    int count;
    float near;                 // how far it stands out, or below 0: it lies on the hull
    float wall;                 // how thick it is
    float blend;                // how far the colours are smoothed, in pixels; 0: it is black
    int round;                  // smoothed along the dial's circle
} Part;

static Part parts[MOST_PARTS];
static int part_count;
static u8 owner[LINES][SCREEN_W];           // the part that each pixel of the original shows, + 1
static DashVertex still[MOST], live[MOST_LIVE];
static int count, live_count;
static const Road *source;

// ---- Shapes --------------------------------------------------------------------

static Part *part(float near, float wall, float blend) {
    Part *p = &parts[part_count++];
    *p = (Part){.near = near, .wall = wall, .blend = blend};
    return p;
}

static void point(Part *p, float x, float y) { if (p->count < MOST_POINTS) p->at[p->count++] = (P){x, y}; }

#define SHAPE(near, wall, blend, ...) do { static const float at[] = {__VA_ARGS__}; Part *p = part(near, wall, blend); \
    for (int i = 0; i + 1 < (int)(sizeof at / sizeof *at); i += 2) point(p, at[i], at[i + 1]); } while (0)

static P on_dial(float radius, float degrees) {
    return (P){DIAL_X + radius * sinf(degrees * FOLD), DIAL_Y - radius * cosf(degrees * FOLD) / HIGH};
}

static void sector(float near, float wall, float blend, float inside, float outside, float from, float to) {
    Part *p = part(near, wall, blend);
    int steps = (int)ceilf((to - from) / 6);
    p->round = 1;
    for (int i = 0; i <= steps; i++) { P a = on_dial(outside, from + (to - from) * i / steps); point(p, a.x, a.y); }
    for (int i = steps; i >= 0 && inside > 0; i--) { P a = on_dial(inside, from + (to - from) * i / steps); point(p, a.x, a.y); }
    if (!inside) point(p, DIAL_X, DIAL_Y);
}

static void ring(float near, float wall, float blend, float inside, float outside) {
    for (int i = 0; i < 4; i++) sector(near, wall, blend, inside, outside, i * 90, i * 90 + 90);
}

static void shapes(void) {
    enum { ON_HULL = -1 };
    // The dark below the dashboard, then the hull from left to right.
    SHAPE(0, 0, 3, 40,176, 290,176, 290,212, 40,212);
    SHAPE(ON_HULL, 0, 1.6f, -140,212, -140,165, -60,149, 0,138, 6,136.7f, 13,135, 24.3f,133, 35.7f,131.2f, 49.3f,130, 72,129, 107,129, 109.3f,136, 110,150, 95,172,
          75,170.3f, 71.4f,168.2f, 62.5f,167.6f, 50,170, 45,171.5f, 47.3f,177, 52.5f,178.2f, 55,186.8f, 56.4f,191.5f, 58,192.2f, 59,200, 60,212);
    SHAPE(ON_HULL, 0, 2, 107,129, 214,129, 212.2f,136, 212,150, 110,150, 109.3f,136);
    SHAPE(ON_HULL, 0, 2, 214,129, 247.8f,129.9f, 271,130.5f, 283,131.1f, 254.3f,164.2f, 235,163.4f, 228,163, 212,150, 212.2f,136);
    SHAPE(ON_HULL, 0, 2, 283,131.1f, 293,132.6f, 303,134.5f, 312,136, 320,137.6f, 340,141.2f, 281,171.6f, 268,167.5f, 254.3f,164.2f);
    SHAPE(ON_HULL, 0, 2, 340,141.2f, 460,163, 460,212, 270,212, 272.9f,200, 274.3f,189.7f, 276.4f,182.6f, 279.6f,176.2f, 281,171.6f);
    // The ledge below it on the right.
    SHAPE(ON_HULL, 0, 1.3f, 228,163, 235,163.4f, 254.3f,164.2f, 268,167.5f, 281,171.6f, 279.6f,176.2f, 276.4f,182.6f, 274.3f,189.7f, 272.9f,200, 270,212,
          262,212, 265,200, 267,193, 262.9f,189.6f, 255.7f,185.6f, 249.6f,183.2f, 241,182, 228,181.6f);
    SHAPE(ON_HULL, 0, 1.2f, 235,167, 252.3f,168, 252.8f,170, 248.6f,172.2f, 243,171.2f, 235,170);
    SHAPE(ON_HULL, 0, 1.2f, 260.5f,171.2f, 279.2f,176.2f, 273.2f,180.2f, 266,177.6f, 259,174.8f, 253,172);
    // The ledge on the left, with the edge of the big panel.
    SHAPE(ON_HULL, 0, 1.2f, 45,171.5f, 50,170, 62.5f,167.6f, 71.4f,168.2f, 62,171.2f, 53.6f,174, 47.3f,177);
    SHAPE(ON_HULL, 0, 1.2f, 47.3f,177, 53.6f,174, 62,171.2f, 71.4f,168.2f, 75,170.3f, 72.4f,176.4f, 60,177.6f, 52.5f,178.6f);
    SHAPE(ON_HULL, 0, 1.4f, 52.5f,178.6f, 60,177.6f, 72.4f,176.4f, 70.7f,183.8f, 68,185.6f, 63,188.8f, 58,192.3f, 56.4f,191.5f, 55,186.8f);
    SHAPE(ON_HULL, 0, 1.2f, 75,170.3f, 81,166.2f, 83,170, 82.3f,176, 80,182.6f, 70.7f,183.8f, 72.4f,176.4f);
    SHAPE(ON_HULL, 0, 1.5f, 81,143.2f, 86,142, 95,141, 95,181, 80,182.6f, 82.3f,176, 83,170, 86.5f,166.4f, 81,166.2f, 80,159.7f, 78.6f,153.2f, 77.2f,147.4f);
    SHAPE(ON_HULL, 0, 1.3f, 46.2f,177, 52.5f,178.6f, 55,186.8f, 56.4f,191.5f, 58,192.2f, 59,200, 60,212, 54,212, 53,200, 51,190.3f, 49.3f,183.8f);
    // The scanner on its foot.
    SHAPE(0.35f, 0.2f, 1.2f, 41,150, 53.8f,149, 53.2f,153, 50.9f,161, 45,159, 40,157, 39.2f,155.5f);
    SHAPE(0.36f, 0, 0.7f, 53.6f,150, 55,150, 54.3f,154, 53,158, 51.9f,158);
    SHAPE(0.6f, 0.35f, 0.9f, 22.1f,136.2f, 24.5f,133.8f, 30,132, 51,132, 57,133, 65,133, 71,135.9f, 73.9f,138.2f, 73.9f,145, 71.4f,147, 67,148.7f, 57,150.3f, 36,152,
          31.5f,152.8f, 26.5f,152.8f, 23.4f,148.6f);
    SHAPE(0.62f, 0, 0.5f, 24.1f,137, 25,137, 25.6f,144, 27,152, 25.9f,152, 24.9f,146);
    SHAPE(0.62f, 0, 0.5f, 28.1f,136, 29.6f,135, 29.2f,143, 30.1f,150.6f, 33.4f,152.4f, 29,152.4f, 28.7f,147);
    SHAPE(0.64f, 0, 1.2f, 30,135.4f, 35,132.4f, 37,132, 51,132, 57,133, 65,133, 71,135.9f, 72.2f,137.2f, 41,138, 40.2f,140, 38,140);
    SHAPE(0.66f, 0, 1.2f, 41,138, 72.2f,137.2f, 73.9f,138.4f, 73.9f,145, 72.4f,146, 60,148.3f, 44.3f,149.1f, 41,148.6f, 39.7f,143, 40.2f,140);
    SHAPE(0.67f, 0, 0.6f, 44,147, 50,146.9f, 59.3f,145, 68,144.2f, 73,143.9f, 73,145, 60,146.7f, 51,148.2f, 44.3f,148.2f);
    // The two boxes with their displays.
    SHAPE(0.45f, 0.35f, 1.1f, 91,143, 92.5f,141.5f, 95,140.4f, 100.7f,138.2f, 105,138, 107.4f,139.6f, 111.2f,136.4f, 114.3f,135.1f, 116,136.2f, 118,137, 126.5f,137, 127.6f,138.4f,
          130,137, 133,135.1f, 135,135.1f, 137,137, 142,137.6f, 152,142, 152,188, 92.4f,188, 91,186.8f);
    SHAPE(0.45f, 0.35f, 1.1f, 175,142, 183,137.6f, 187.9f,137, 189.3f,135.1f, 193,135.1f, 196.8f,137.6f, 200,138, 206,138, 209.3f,135.1f, 213,135.1f, 215.7f,136.5f, 221,137, 225,138.4f,
          230,139.2f, 233,141.4f, 234,143, 234,187, 232.8f,188, 175,188);
    SHAPE(0.46f, 0, 0.8f, 95,140.6f, 100.7f,138.2f, 105,138, 107.4f,139.6f, 111.2f,136.4f, 114.3f,135.1f, 116,136.2f, 118,137, 126.5f,137, 127.6f,138.4f,
          130,137, 133,135.1f, 135,135.1f, 137,137, 135.5f,139, 130,141, 108,141, 95,141.2f);
    SHAPE(0.46f, 0, 0.8f, 189.3f,135.1f, 193,135.1f, 196.8f,137.6f, 200,138, 206,138, 209.3f,135.1f, 213,135.1f, 215.7f,136.5f, 221,137, 225,138.4f,
          230,139.2f, 232.4f,141.2f, 206,141, 197.5f,140);
    SHAPE(0.46f, 0, 0.7f, 91,166, 128,166, 128,167, 91,167);
    SHAPE(0.46f, 0, 0.7f, 91,168, 128,168, 128,169, 91,169);
    SHAPE(0.46f, 0, 0.7f, 200,166, 234,166, 234,167, 200,167);
    SHAPE(0.46f, 0, 0.7f, 200,168, 234,168, 234,169, 200,169);
    SHAPE(0.46f, 0, 0.6f, 91,186, 152,186, 152,188, 92.4f,188, 91,186.8f);
    SHAPE(0.46f, 0, 0.6f, 175,187, 234,187, 232.8f,188, 175,188);
    SHAPE(0.47f, 0, 0.4f, 94,148, 130,148, 130,165, 95,165, 94,164);
    SHAPE(0.47f, 0, 0.4f, 196,148, 230,148, 231,149, 231,164, 230,165, 196,165);
    // The dial: a rim around the speed, a smaller one around air and fuel.
    ring(0.8f, 0.45f, 0.7f, 35.2f, 41.6f);
    ring(0.7f, 0, 0, 20, 35.6f);
    SHAPE(0.85f, 0.3f, 0.8f, 149,179.5f, 155,182.6f, 162.5f,183.9f, 170,182.6f, 176,179.5f, 176,212, 149,212);
    ring(0.93f, 0.2f, 0.6f, 16.3f, 20.6f);
    ring(0.8f, 0, 0, 9.6f, 16.6f);
    SHAPE(0.92f, 0.1f, 1, 145.4f,167, 179.6f,167, 179.6f,170, 145.4f,170);
    ring(0.95f, 0.1f, 1.3f, 0, 10.2f);
}

// ---- Colours -------------------------------------------------------------------

static int inside(const Part *p, float x, float y) {
    int in = 0;
    for (int i = 0, j = p->count - 1; i < p->count; j = i++) {
        P a = p->at[i], b = p->at[j];
        if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

static int plate(int c) {                            // not space, letters, lamps or gauges
    return c >= FIRST_PLATE && c <= LAST_PLATE && c != LETTER && c != LETTER_SHADED && c != WINDOW && c != SHINE && c != LAMP && c != LAMP_SHADED;
}

static void find_owners(void) {
    memset(owner, 0, sizeof owner);
    for (int i = 0; i < part_count; i++) for (int y = 0; y < LINES; y++) for (int x = 0; x < SCREEN_W; x++) {
        if (plate(source->scene[TOP + y][x]) && inside(&parts[i], x + 0.5f, TOP + y + 0.5f)) owner[y][x] = i + 1;
    }
}

// The original's colours around a point. The blend widens until it finds some of the part's pixels.
static void blend(int i, float x, float y, float *colour) {
    const Part *p = &parts[i];
    colour[0] = colour[1] = colour[2] = 0;
    colour[3] = 1;
    if (!p->blend) return;
    int ring_from = i, ring_to = i;
    while (p->round && ring_from && parts[ring_from - 1].round && parts[ring_from - 1].near == p->near) ring_from--;
    while (p->round && ring_to + 1 < part_count && parts[ring_to + 1].round && parts[ring_to + 1].near == p->near) ring_to++;
    float dx = x - DIAL_X, dy = (y - DIAL_Y) * HIGH, radius = sqrtf(dx * dx + dy * dy);
    int polar = p->round && radius > 11;
    for (float size = p->blend; ; size *= 2) {
        float sum = 0, rgb[3] = {0}, reach = polar ? size * 5 + 2 : size * 2.5f + 1;
        int x0 = SDL_max((int)(x - reach), 0), x1 = SDL_min((int)(x + reach), SCREEN_W - 1);
        int y0 = SDL_max((int)(y - reach) - TOP, 0), y1 = SDL_min((int)(y + reach) - TOP, LINES - 1);
        for (int v = y0; v <= y1; v++) for (int u = x0; u <= x1; u++) {
            if (owner[v][u] <= ring_from || owner[v][u] > ring_to + 1) continue;
            float ox = u + 0.5f - x, oy = v + 0.5f + TOP - y, far;
            if (polar) {
                float ax = u + 0.5f - DIAL_X, ay = (v + 0.5f + TOP - DIAL_Y) * HIGH, along = (ax * dy - ay * dx) / radius, out = sqrtf(ax * ax + ay * ay) - radius;
                far = out * out + along * along / 9;
            } else far = ox * ox + oy * oy;
            float w = expf(-far / (2 * size * size));
            const u8 *c = source->colours[source->scene[TOP + v][u]];
            for (int k = 0; k < 3; k++) rgb[k] += w * c[k];
            sum += w;
        }
        if (sum > 0.02f || size > 200) {
            for (int k = 0; k < 3; k++) colour[k] = sum ? rgb[k] / sum / 255 : 0;
            return;
        }
    }
}

// ---- Triangles -----------------------------------------------------------------

static float smooth(float a, float b, float x) { x = SDL_clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }

// The hull comes closer at the bottom and around the player's sides.
static float hull(float x, float y) { return 0.35f * smooth(129, 205, y) + 0.4f * smooth(90, 200, fabsf(x - 160)) * smooth(129, 160, y); }

static float nearness(const Part *p, float x, float y) { return p->near < 0 ? hull(x, y) : p->near; }

static void add(int i, float x, float y) {
    if (count == MOST) return;
    DashVertex *v = &still[count++];
    *v = (DashVertex){x, y, nearness(&parts[i], x, y), i};
    blend(i, x, y, v->colour);
}

static int clip(const P *in, int n, P *out, int axis, float at, int above) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        P a = in[i], b = in[(i + 1) % n];
        float da = (axis ? a.y : a.x) - at, db = (axis ? b.y : b.x) - at;
        if (!above) { da = -da; db = -db; }
        if (da >= 0) out[m++] = a;
        if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
            // Always from the same end, so that the neighbour across this edge gets the very same point.
            if (a.x > b.x || (a.x == b.x && a.y > b.y)) { P c = a; float dc = da; a = b; b = c; da = db; db = dc; }
            float t = da / (da - db);
            out[m++] = (P){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        }
    }
    return m;
}

static float cross(P a, P b, P c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

static void triangle(int i, P a, P b, P c) {         // cut into small cells, so that the colours can follow the picture
    float x0 = fminf(a.x, fminf(b.x, c.x)), x1 = fmaxf(a.x, fmaxf(b.x, c.x)), y0 = fminf(a.y, fminf(b.y, c.y)), y1 = fmaxf(a.y, fmaxf(b.y, c.y));
    float cell = parts[i].blend < 1 ? 1.5f : 2.5f;
    for (int v = (int)floorf(y0 / cell); v * cell < y1; v++) for (int u = (int)floorf(x0 / cell); u * cell < x1; u++) {
        if (u * cell > SCREEN_W || (u + 1) * cell < 0) {        // beyond the picture: one long cell is enough
            if (u * cell > SCREEN_W && u > (int)floorf(x0 / cell) && (u - 1) * cell > SCREEN_W) continue;
            if ((u + 1) * cell < 0 && u > (int)floorf(x0 / cell)) continue;
        }
        float left = u * cell, right = left + cell;
        if (left > SCREEN_W) right = x1 + 1;
        else if (right < 0) right = floorf(-0.001f / cell) * cell;
        P s[12] = {a, b, c}, t[12];
        int n = clip(s, 3, t, 0, left, 1);
        n = clip(t, n, s, 0, right, 0);
        n = clip(s, n, t, 1, v * cell, 1);
        n = clip(t, n, s, 1, (v + 1) * cell, 0);
        for (int k = 2; k < n; k++) if (fabsf(cross(s[0], s[k - 1], s[k])) > 1e-5f) { add(i, s[0].x, s[0].y); add(i, s[k - 1].x, s[k - 1].y); add(i, s[k].x, s[k].y); }
    }
}

static void fill(int i) {                            // cut off one corner after another
    const Part *p = &parts[i];
    P at[MOST_POINTS];
    int n = p->count;
    float area = 0;
    for (int k = 0; k < n; k++) { P a = p->at[k], b = p->at[(k + 1) % n]; area += a.x * b.y - b.x * a.y; }
    for (int k = 0; k < n; k++) at[k] = p->at[area > 0 ? k : n - 1 - k];
    while (n > 2) {
        int k = 0;
        for (; k < n; k++) {
            P a = at[(k + n - 1) % n], b = at[k], c = at[(k + 1) % n];
            int ear = cross(a, b, c) > -1e-6f;
            for (int j = 0; ear && j < n; j++) if (j != k && j != (k + n - 1) % n && j != (k + 1) % n
                && cross(a, b, at[j]) > 1e-4f && cross(b, c, at[j]) > 1e-4f && cross(c, a, at[j]) > 1e-4f) ear = 0;
            if (ear) break;
        }
        if (k == n) { SDL_Log("The dashboard's part %d crosses itself", i); return; }
        triangle(i, at[(k + n - 1) % n], at[k], at[(k + 1) % n]);
        memmove(at + k, at + k + 1, (--n - k) * sizeof *at);
    }
}

static void walls(int i) {                           // the sides of a part that stands out, in its shade
    const Part *p = &parts[i];
    for (int k = 0; k < p->count; k++) {
        P a = p->at[k], b = p->at[(k + 1) % p->count];
        int first = count;
        for (int j = 0; j < 6; j++) { P q = j == 0 || j == 1 || j == 5 ? a : b; add(i, q.x, q.y); }
        for (int j = first; j < count; j++) {
            int n = j - first;
            if (n == 1 || n == 2 || n == 3) still[j].near -= p->wall;
            for (int c = 0; c < 3; c++) still[j].colour[c] *= 0.5f;
        }
    }
}

int dash_build(const Road *road, const DashVertex **out) {
    source = road;
    count = part_count = 0;
    shapes();
    find_owners();
    for (int i = 0; i < part_count; i++) {
        if (parts[i].wall > 0) walls(i);
        fill(i);
    }
    *out = still;
    return count;
}

// ---- What moves ----------------------------------------------------------------

enum { LIVE_ORDER = 90 };

static void quad(P a, P b, P c, P d, float near, float order, const u8 *rgb) {
    const P at[6] = {a, b, c, c, d, a};
    for (int i = 0; i < 6 && live_count < MOST_LIVE; i++)
        live[live_count++] = (DashVertex){at[i].x, at[i].y, near, order, {rgb[0] / 255.f, rgb[1] / 255.f, rgb[2] / 255.f, 1}};
}

static const u8 *colour_at(const Road *road, const u8 *shown, P p) {
    return road->colours[shown[SDL_clamp((int)p.y, 0, SCREEN_H - 1) * SCREEN_W + SDL_clamp((int)p.x, 0, SCREEN_W - 1)]];
}

// One field of a dial, and the dark line before it, which is about a pixel wide.
static void field(const Road *road, const u8 *shown, float inside_, float outside, float from, float to, float near) {
    float turn = (from + to) / 2;
    int cut = fabsf(turn) > 150 && inside_ > 20;         // the foot of the dial covers most of this one
    const u8 *rgb = colour_at(road, shown, cut ? on_dial(33, turn < 0 ? -151 : 151) : on_dial((inside_ + outside) / 2, turn));
    float in = 0.45f / inside_ / FOLD, out = 0.45f / outside / FOLD;
    int steps = 3;
    P middle = on_dial((inside_ + outside) / 2, from);
    quad(on_dial(inside_, from - in), on_dial(outside, from - out), on_dial(outside, from + out), on_dial(inside_, from + in), near, LIVE_ORDER, colour_at(road, shown, middle));
    for (int i = 0; i < steps; i++) {
        float a = i / (float)steps, b = (i + 1) / (float)steps;
        quad(on_dial(inside_, from + in + (to - from - 2 * in) * a), on_dial(outside, from + out + (to - from - 2 * out) * a),
             on_dial(outside, from + out + (to - from - 2 * out) * b), on_dial(inside_, from + in + (to - from - 2 * in) * b), near, LIVE_ORDER, rgb);
    }
}

// Letters and digits keep their pixels, but stand out a little. keep: which colours to take.
static void pixels(const Road *road, const u8 *picture, int x0, int y0, int x1, int y1, float near, int letters) {
    static const u8 shade[3] = {24, 36, 44};
    for (int y = y0; y < y1; y++) for (int x = x0, end; x < x1; x = end) {
        int c = picture[y * SCREEN_W + x];
        for (end = x + 1; end < x1 && picture[y * SCREEN_W + end] == c; end++) {}
        if (letters && c != LETTER && c != LETTER_SHADED) continue;
        P a = {x, y}, b = {end, y}, d = {end, y + 1}, e = {x, y + 1};
        quad(a, b, d, e, near, LIVE_ORDER + 1, road->colours[c]);
        if (letters) quad(a, b, d, e, near - 0.12f, LIVE_ORDER, shade);
    }
}

static void lamp(const Road *road, const u8 *shown, float x, float y, float near) {
    static const u8 socket[3] = {40, 60, 68}, shine[3] = {246, 255, 255};
    const u8 *rgb = colour_at(road, shown, (P){x + 0.1f, y});
    const u8 dark[3] = {rgb[0] * 0.8f, rgb[1] * 0.8f, rgb[2] * 0.8f};
    for (int i = 0; i < 4; i++) {
        float size[4] = {2.3f, 1.7f, 1.2f, 0.55f}, off = i == 3 ? 0.75f : i == 2 ? 0.3f : 0;
        for (int k = 0; k < 8; k++) {
            float a = k * 45 * FOLD, b = a + 22.5f * FOLD, c = a + 45 * FOLD, mx = x + off, my = y - off;
            #define AT(t) (P){mx + size[i] * sinf(t), my - size[i] * cosf(t) / HIGH}
            quad((P){mx, my}, AT(a), AT(b), AT(c), near + i * 0.02f, LIVE_ORDER + i, i == 0 ? socket : i == 1 ? dark : i == 2 ? rgb : shine);
            #undef AT
        }
    }
}

int dash_live(const Road *road, const u8 *shown, const DashVertex **out) {
    static const float speed[] = {0, 7.8f, 15.2f, 23, 31.5f, 40, 49, 58, 68.3f, 79, 90, 101, 111, 121, 130.5f, 140, 149, 160}, tank[] = {0, 15.2f, 31.3f, 48, 68, 90};
    const u8 *scene = &road->scene[0][0];
    live_count = 0;
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 17; i++) field(road, shown, 20.6f, 35.4f, side < 0 ? -speed[i + 1] : speed[i], side < 0 ? -speed[i] : speed[i + 1], 0.72f);
        for (int half = 0; half < 2; half++) for (int i = 0; i < 5; i++) {
            float a = half ? 180 - tank[i + 1] : tank[i], b = half ? 180 - tank[i] : tank[i + 1];
            field(road, shown, 10, 16.5f, side < 0 ? -b : a, side < 0 ? -a : b, 0.82f);
        }
    }
    pixels(road, shown, 95, 149, 130, 165, 0.48f, 0);
    pixels(road, shown, 196, 149, 230, 165, 0.48f, 0);
    pixels(road, scene, 92, 169, 128, 186, 0.5f, 1);
    pixels(road, scene, 198, 169, 234, 186, 0.5f, 1);
    pixels(road, scene, 150, 184, 176, 193, 0.9f, 1);
    pixels(road, scene, 152, 159, 174, 176, 0.99f, 1);
    lamp(road, shown, 97.5f, 144.4f, 0.48f);
    lamp(road, shown, 227.5f, 144.4f, 0.48f);
    // The scanner's window.
    for (int x = 42; x < 71; x++) {             // it fills from the left on the way to the end of the road
        float a = x, b = x + 1;
        #define UPPER(x) ((x) < 45 ? 143 - ((x) - 42) * 0.667f : 141 - ((x) - 45) * 0.042f)
        #define LOWER(x) ((x) < 44 ? 146.4f + ((x) - 42) * 0.25f : 146.9f - ((x) - 44) * 0.104f)
        quad((P){a, UPPER(a)}, (P){b, UPPER(b)}, (P){b, LOWER(b)}, (P){a, LOWER(a)}, 0.68f, LIVE_ORDER, colour_at(road, shown, (P){x + 0.5f, (UPPER(x + 0.5f) + LOWER(x + 0.5f)) / 2}));
    }
    *out = live;
    return live_count;
}
