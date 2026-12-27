// The ship as small drawings from many angles. As the sprites of its time were,
// they are made from a model: it is drawn once at each angle, with few pixels
// and the few colours of the original's ship. The model is a sum of simple
// shapes in the original's pixels: x to the right, y up, z forward.
#include <math.h>
#include "ship.h"

typedef struct { float x, y, z; } V;
enum { HULL, TUBE, WING, POD, CANOPY, GRILLE, NOZZLE };

static V sub(V a, V b) { return (V){a.x - b.x, a.y - b.y, a.z - b.z}; }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float least(float a, float b) { return a < b ? a : b; }
static float most(float a, float b) { return a > b ? a : b; }
static float within(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

static float egg(V p, V middle, V size) {
    V a = sub(p, middle), b = {a.x / size.x, a.y / size.y, a.z / size.z}, c = {b.x / size.x, b.y / size.y, b.z / size.z};
    float k = sqrtf(dot(b, b)), g = sqrtf(dot(c, c));
    return g > 0 ? k * (k - 1) / g : -least(size.x, least(size.y, size.z));
}

static float rod(V p, V a, V b, float from, float to) {         // round, and thinner or thicker towards b
    V d = sub(b, a), q = sub(p, a);
    float t = within(dot(q, d) / dot(d, d), 0, 1);
    V r = {q.x - d.x * t, q.y - d.y * t, q.z - d.z * t};
    return sqrtf(dot(r, r)) - (from + (to - from) * t);
}

static float melt(float a, float b, float k) { float h = most(k - fabsf(a - b), 0) / k; return least(a, b) - h * h * k / 4; }

// How far a point is from the ship, and what is there. The ship is the same on both sides.
static float model(V p, int *what) {
    p.x = fabsf(p.x);
    float body = rod(p, (V){0, 6, -24}, (V){0, 6.2f, -4}, 3.5f, 3), nose = egg(p, (V){0, 5.6f, -3}, (V){4.6f, 3.2f, 8.5f});
    // The wing is a flat triangle from the nose to the pods.
    float along = within((p.z + 22) / 23, 0, 1), reach = 11 - 8.5f * along;
    V w = {most(p.x - reach, 0), p.y - (4.6f + 0.10f * p.x), most(fabsf(p.z + 10.5f) - 10.5f, 0)};
    float wing = sqrtf(dot(w, w)) - 1.5f;
    float pod = rod(p, (V){10.4f, 4.9f, -24}, (V){7.4f, 5.2f, -7}, 4.4f, 1.8f);
    pod = most(pod, -25.5f - p.z);
    float fin = rod(p, (V){3, 7, -23}, (V){8, 11, -13}, 0.9f, 0.7f);
    float canopy = egg(p, (V){0, 8.8f, -4}, (V){3.1f, 3.6f, 5.2f});
    float d = melt(melt(body, nose, 3), wing, 2.5f);
    *what = p.x < 3.2f && body < wing ? TUBE : HULL;
    if (fin < d) { d = fin; *what = WING; }
    if (pod < d) { d = pod; *what = POD; }
    if (canopy < d) { d = canopy; *what = CANOPY; }
    if (*what == POD && p.z < -25.2f && hypotf(p.x - 10.6f, p.y - 4.9f) < 3.6f) *what = NOZZLE;
    float rear = hypotf(p.x, p.y - 6);
    if (*what == TUBE && p.z < -24.5f && rear < 2.6f && rear > 1.3f) *what = GRILLE;
    return d;
}

static V turned(V p, float a, int axis) {
    float c = cosf(a), s = sinf(a);
    if (axis == 0) return (V){p.x, p.y * c - p.z * s, p.y * s + p.z * c};
    if (axis == 1) return (V){p.x * c + p.z * s, p.y, p.z * c - p.x * s};
    return (V){p.x * c - p.y * s, p.x * s + p.y * c, p.z};
}

// The colours of the original's ship, from dark to light.
static const u8 blues[][3] = {{12, 40, 101}, {20, 60, 138}, {36, 93, 170}, {56, 125, 186}, {89, 154, 198}, {121, 182, 210}, {150, 203, 222}};
static const u8 glass[][3] = {{0, 0, 90}, {0, 0, 130}, {30, 40, 170}, {240, 250, 255}};
static const u8 embers[][3] = {{0, 0, 0}, {0, 0, 1}, {0, 0, 2}, {0, 0, 3}};      // the engine's inside: 1 on a stripe, 2 near the middle
enum { EMBER = 0xFE };                                  // their alpha
static const V middle = {0, 5, -14};

static const u8 *paint(V p, int what, V n) {        // n: which way it faces
    V sun = {-0.42f, 0.78f, -0.46f};
    float light = 0.34f + 0.66f * most(dot(n, sun), 0);
    if (what == NOZZLE) return embers[((int)floorf(p.y * 0.9f + 20) & 1) + 2 * (hypotf(fabsf(p.x) - 10.6f, p.y - 4.9f) < 1.6f)];
    if (what == CANOPY) return glass[dot(n, (V){0.35f, 0.75f, -0.55f}) > 0.955f ? 3 : light > 0.85f ? 2 : light > 0.55f ? 1 : 0];
    if (what == GRILLE) return blues[0];
    if (what == WING) light += 0.14f;
    if (what == TUBE) light += 0.08f;
    if (what == POD) light -= 0.05f;
    return blues[(int)within((light - 0.28f) * 8.2f, 0, 6)];
}

void ship_sprite(float above, float turn, float nose, float roll, float size, u32 *argb) {
    enum { FINE = 3, ROOM = 20 };
    V ray = {0, 0, 1};
    // From the viewer to the model: undo the look from above, then the turn, the nose and the roll.
    #define INTO(v) turned(turned(turned(turned(v, above, 0), -turn, 1), nose, 0), roll, 2)
    ray = INTO(ray);
    for (int y = 0; y < SPRITE_HIGH; y++) for (int x = 0; x < SPRITE_WIDE; x++) {
        int hits = 0, votes[FINE * FINE];
        const u8 *seen[FINE * FINE];
        for (int k = 0; k < FINE * FINE; k++) {
            V at = {(x - SPRITE_WIDE / 2 + (k % FINE + 0.5f) / FINE) * size, (SPRITE_HIGH / 2 - y - (k / FINE + 0.5f) / FINE) * 1.2f * size, -40};
            V p = INTO(at);
            p.x += middle.x; p.y += middle.y; p.z += middle.z;
            int what = 0;
            V away = sub(p, (V){0, 5, -13});            // nothing is farther than this from its middle
            float pass = dot(away, ray);
            if (dot(away, away) - pass * pass > ROOM * ROOM) continue;
            for (float far = -pass - ROOM, d; far < ROOM - pass; far += most(d, 0.05f) * 0.85f) {
                V q = {p.x + ray.x * far, p.y + ray.y * far, p.z + ray.z * far};
                d = model(q, &what);
                if (d > 0.06f) continue;
                int o;
                float e = 0.15f;
                V n = {model((V){q.x + e, q.y, q.z}, &o) - model((V){q.x - e, q.y, q.z}, &o), model((V){q.x, q.y + e, q.z}, &o) - model((V){q.x, q.y - e, q.z}, &o),
                       model((V){q.x, q.y, q.z + e}, &o) - model((V){q.x, q.y, q.z - e}, &o)};
                float l = sqrtf(dot(n, n)) + 1e-6f;
                n = (V){n.x / l, n.y / l, n.z / l};
                // Light and shade stay with the world while the ship turns.
                V world = turned(turned(turned(n, -roll, 2), -nose, 0), turn, 1);
                seen[hits++] = paint(q, what, world);
                break;
            }
        }
        argb[y * SPRITE_WIDE + x] = 0;
        if (hits * 2 <= FINE * FINE) continue;
        int best = 0;
        for (int i = 0; i < hits; i++) {            // the colour that most of the pixel has
            votes[i] = 0;
            for (int j = 0; j < hits; j++) votes[i] += seen[i] == seen[j];
            if (seen[i] == glass[3]) votes[i] += 3;
            if (votes[i] > votes[best]) best = i;
        }
        int inside = seen[best] >= embers[0] && seen[best] <= embers[3];
        argb[y * SPRITE_WIDE + x] = (u32)(inside ? EMBER : 0xFF) << 24 | seen[best][0] << 16 | seen[best][1] << 8 | seen[best][2];
    }
    #undef INTO
}

void ship_flames(const u32 *argb, int flame, u32 *out) {
    static const u32 fires[4][4] = {{0xFF281432, 0xFF281432, 0xFF14081E, 0xFF14081E}, {0xFFD60800, 0xFFD60800, 0xFFFF3400, 0xFFFF3400},
        {0xFFD60800, 0xFFFF9628, 0xFFFF3400, 0xFFFF9628}, {0xFFFF3400, 0xFFFF3400, 0xFFFF9628, 0xFFFF6500}};
    for (int i = 0; i < SPRITE_WIDE * SPRITE_HIGH; i++) out[i] = argb[i] >> 24 == EMBER ? fires[flame + 1][argb[i] & 3] : argb[i];
}
