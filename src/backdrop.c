// What moves behind the launcher: a chequered road under a night sky, in the
// colours of the game's title. It is drawn here, so it is there before the
// player has added any game.
#include "launcher.h"
#include <stdlib.h>

enum { HIGH = 200, MOST_WIDE = 640, SKY = 78 };
static SDL_Texture *texture;
static int wide;
static u32 px[HIGH][MOST_WIDE];
static float cloud[HIGH][MOST_WIDE];

static float speck(int x, int y) {              // 0 to 1, the same every time
    u32 h = (u32)x * 374761393u + (u32)y * 668265263u;
    h = (h ^ h >> 13) * 1274126177u;
    return ((h ^ h >> 16) & 0xFFFF) / 65535.f;
}

static float noise(float x, float y) {
    int ix = (int)SDL_floorf(x), iy = (int)SDL_floorf(y);
    float fx = x - ix, fy = y - iy;
    fx *= fx * (3 - 2 * fx);
    fy *= fy * (3 - 2 * fy);
    float a = speck(ix, iy), b = speck(ix + 1, iy), c = speck(ix, iy + 1), d = speck(ix + 1, iy + 1);
    return a + (b - a) * fx + (c - a + (a - b - c + d) * fx) * fy;
}

void backdrop_forget(void) {
    if (texture) SDL_DestroyTexture(texture);
    texture = NULL;
}

static u32 colour(float r, float g, float b, float light, int x, int y) {
    static const float grain[4] = {0.1f, 0.6f, 0.85f, 0.35f};       // few shades with dots between them, as in the title
    float dot = grain[(x & 1) + (y & 1) * 2], v[3] = {r * light, g * light, b * light};
    u32 out = 0xFF;
    for (int k = 0; k < 3; k++) out = out << 8 | (u32)(SDL_clamp(SDL_floorf(v[k] / 8 + dot) * 8, 0, 255));
    return out;
}

void backdrop_draw(SDL_Renderer *renderer, int w, int h, double now) {
    int need = SDL_clamp((int)(HIGH * 0.6f * w / h + 0.5f) * 2, 160, MOST_WIDE);
    if (!texture || need != wide) {
        backdrop_forget();
        wide = need;
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, wide, HIGH);
        if (texture && !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_PIXELART)) SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        for (int y = 0; y < HIGH; y++) for (int x = 0; x < wide; x++) {
            float u = x * 0.018f + y * 0.012f, v = y * 0.045f - x * 0.006f;
            float n = noise(u * 2, v * 2) * 0.55f + noise(u * 5 + 9, v * 5) * 0.3f + noise(u * 11, v * 11 + 5) * 0.15f;
            cloud[y][x] = SDL_max(0, n - 0.42f) * 2;
        }
    }
    float middle = wide / 2.f, along = (float)SDL_fmod(now * 0.9, 2);
    for (int y = 0; y < HIGH; y++) for (int x = 0; x < wide; x++) {
        float down = y + 0.5f - SKY, far = down > 0 ? 130 / down : 1e6f, across = (x + 0.5f - middle) * far / 100;
        if (down > 0.5f && SDL_fabsf(across) < 2.94f) {
            int odd = ((int)SDL_floorf(across + 0.5f) + (int)SDL_floorf(far * 1.4f + along)) & 1;
            float light = SDL_min(0.62f, 0.08f + down / 190);
            px[y][x] = odd ? colour(150, 0, 150, light, x, y) : colour(70, 145, 235, light, x, y);
        } else {
            float star = speck(x + 700, y), twinkle = 0.7f + 0.3f * SDL_sinf((float)now * 2 + star * 9000);
            px[y][x] = star > 0.9975f ? colour(200, 210, 255, twinkle * (star > 0.9992f ? 1 : 0.5f), x, y) : colour(26, 24, 92, cloud[y][x], x, y);
        }
    }
    SDL_UpdateTexture(texture, NULL, px, sizeof *px);
    SDL_RenderTexture(renderer, texture, NULL, NULL);
}
