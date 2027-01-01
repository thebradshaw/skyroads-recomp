#include "view3d.h"
#include "host.h"
#include "dash3d.h"
#include "ship.h"
#include "settings.h"
#define font8x8_basic view3d_font       // the host has its own copy
#include "../third_party/font8x8/font8x8_basic.h"
#include <SDL3/SDL_opengl.h>
#include <stddef.h>
#include <stdlib.h>

// The renderer keeps its own OpenGL context. This one shares its textures with
// it, so neither disturbs the other's state.

typedef void (APIENTRY *PFN_DepthFunc)(GLenum);
typedef void (APIENTRY *PFN_DrawArrays)(GLenum, GLint, GLsizei);
typedef void (APIENTRY *PFN_Clear)(GLbitfield);
typedef void (APIENTRY *PFN_Enable)(GLenum);
typedef void (APIENTRY *PFN_Disable)(GLenum);
typedef void (APIENTRY *PFN_BlendFunc)(GLenum, GLenum);
typedef void (APIENTRY *PFN_DepthMask)(GLboolean);
typedef void (APIENTRY *PFN_ColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
typedef void (APIENTRY *PFN_Viewport)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *PFN_GenTextures)(GLsizei, GLuint *);
typedef void (APIENTRY *PFN_DeleteTextures)(GLsizei, const GLuint *);
typedef void (APIENTRY *PFN_BindTexture)(GLenum, GLuint);
typedef void (APIENTRY *PFN_TexParameteri)(GLenum, GLenum, GLint);
typedef void (APIENTRY *PFN_GetIntegerv)(GLenum, GLint *);
typedef void (APIENTRY *PFN_Flush)(void);
typedef void (APIENTRY *PFN_TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
#define GL_FUNCTIONS(X) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLCOMPILESHADERPROC, CompileShader) \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, CreateProgram) \
    X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation) X(PFNGLLINKPROGRAMPROC, LinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLUSEPROGRAMPROC, UseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) \
    X(PFNGLUNIFORM1IPROC, Uniform1i) X(PFNGLUNIFORM1FPROC, Uniform1f) X(PFNGLUNIFORM2FPROC, Uniform2f) X(PFNGLUNIFORM3FPROC, Uniform3f) \
    X(PFNGLUNIFORM4FPROC, Uniform4f) X(PFNGLUNIFORM3FVPROC, Uniform3fv) X(PFNGLUNIFORMMATRIX4FVPROC, UniformMatrix4fv) \
    X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) X(PFNGLBUFFERDATAPROC, BufferData) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, DisableVertexAttribArray) X(PFNGLACTIVETEXTUREPROC, ActiveTexture) \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) X(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) \
    X(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) X(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
    X(PFN_DrawArrays, DrawArrays) X(PFN_Clear, Clear) X(PFN_Enable, Enable) \
    X(PFN_Disable, Disable) X(PFN_BlendFunc, BlendFunc) X(PFN_DepthMask, DepthMask) X(PFN_DepthFunc, DepthFunc) X(PFN_ColorMask, ColorMask) \
    X(PFN_Viewport, Viewport) X(PFN_GenTextures, GenTextures) \
    X(PFN_DeleteTextures, DeleteTextures) X(PFN_BindTexture, BindTexture) \
    X(PFN_TexParameteri, TexParameteri) X(PFN_GetIntegerv, GetIntegerv) X(PFN_Flush, Flush) \
    X(PFN_TexImage2D, TexImage2D)
#define X(type, name) static type gl##name##_;
GL_FUNCTIONS(X)
#undef X

#define ROW 84.f                // length of a row in the original's pixels; the original never shows it
#define TALL 1.2f               // its pixels were higher than wide
#define COLUMN 46.f
enum { ROAD_AHEAD = 34, SAMPLES = 4 };

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_GLContext context;
static int es;                  // OpenGL ES 3, as on phones, instead of OpenGL 2.1
static SDL_Texture *shown_texture;
static GLuint shown_id, target, multi_target, multi_colour, multi_depth, resolved, resolved_colour;
static int width, height, two_steps;

// ---- Shaders ---------------------------------------------------------------

static const char place_code[] =        // where a point is on the screen; z in rows from the ship
    "uniform mat4 camera;\n"
    "uniform float classic, half_width;\n"
    "vec4 place(vec3 p) {\n"
    // The original's own perspective, which ends the road after eight rows: a
    // tile's size on the screen is 1 at the ship and 0 at the horizon.
    "    if (classic > 0.5) {\n"
    "        float w = 0.7706 / (1.0 / (1.0 + 0.42 * clamp(p.z, -2.0, 7.95)) - 0.2294);\n"
    "        return vec4(p.x / half_width, w * 0.68 - (70.0 - p.y) / 100.0, w - 0.05, w);\n"      // things stay whole until they are below the dashboard
    "    }\n"
    "    return camera * vec4(p.x, p.y * 1.2, -p.z * 84.0, 1.0);\n"
    "}\n";

static const char scene_code[] =        // the space behind the road, smoothed
    "uniform sampler2D scene;\n"
    "uniform vec4 scene_map;\n"         // scale and offset from the screen to the picture
    "uniform vec2 screen_size;\n"
    "vec3 space(vec2 at) {\n"
    "    vec2 p = (at / screen_size * scene_map.xy + scene_map.zw) * vec2(320.0, 129.0) - 0.5, f = fract(p), i = p - f;\n"
    "    vec2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0, w1 = (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0;\n"
    "    vec2 w3 = f * f * f / 6.0, w2 = 1.0 - w0 - w1 - w3, a = w0 + w1, b = w2 + w3;\n"
    "    vec2 u = i - 0.5 + w1 / a, v = i + 1.5 + w3 / b;\n"
    "    u = clamp(u, vec2(0.5), vec2(319.5, 128.5)); v = clamp(v, vec2(0.5), vec2(319.5, 128.5));\n"
    "    vec2 s = vec2(1.0 / 320.0, 1.0 / 129.0);\n"
    "    return a.y * (a.x * texture2D(scene, u * s).rgb + b.x * texture2D(scene, vec2(v.x, u.y) * s).rgb)\n"
    "         + b.y * (a.x * texture2D(scene, vec2(u.x, v.y) * s).rgb + b.x * texture2D(scene, v * s).rgb);\n"
    "}\n";

static const char screen_vertex[] =
    "attribute vec4 a0; varying vec2 uv;\n"
    "void main() { gl_Position = vec4(a0.xy, 0.0, 1.0); uv = a0.zw; }\n";
static const char space_fragment[] = "void main() { gl_FragColor = vec4(space(gl_FragCoord.xy), 1.0); }\n";
static const char picture_fragment[] =          // enlarged pixels with smooth edges
    "uniform sampler2D picture; uniform vec2 picture_size, pixel; uniform vec4 tint; varying vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = uv * picture_size, i = floor(p) + 0.5;\n"
    "    vec2 e = clamp((fract(p) - 0.5) * pixel, vec2(-0.5 * pixel), vec2(0.5 * pixel));\n"
    "    vec2 d = sign(e) * max(abs(e) - 0.5 * pixel + 0.5, 0.0);\n"
    "    vec4 c = texture2D(picture, (i + d) / picture_size);\n"
    "    if (c.a < 0.004) discard;\n"
    "    gl_FragColor = vec4(c.rgb / c.a, c.a) * tint;\n"
    "}\n";

static const char road_vertex[] =
    "attribute vec4 a0; uniform float ship_z; uniform vec3 ship, middle; uniform vec2 grid; varying vec3 at; varying float code, ahead; varying vec2 shadow;\n"
    "void main() {\n"
    "    at = a0.xyz; code = a0.w; ahead = a0.z - ship_z; gl_Position = place(vec3(a0.xy, ahead));\n"
    // The shadow's pixel on the screen: whole pixels below the ship's own (see sprite_vertex), so that they don't move against each other.
    "    vec4 c = place(middle), g = place(vec3(ship.x, a0.y, ship.z));\n"
    "    shadow = floor(c.xy / c.w * grid * 0.5 + 0.5) + grid * 0.5;\n"
    "    shadow.y -= floor((c.y / c.w - g.y / g.w) * grid.y * 0.5 + 0.5);\n"
    "}\n";
static const char road_fragment[] =              // flat colours, like the original
    "uniform sampler2D sprites; uniform vec3 colours[72]; uniform vec3 ship; uniform vec2 fog; uniform float covering, shadow_size;\n"
    "varying vec3 at; varying float code, ahead; varying vec2 shadow;\n"
    "void main() {\n"
    "    if (covering > 0.5 && at.y < 0.01) discard;\n"     // only what stands on the road
    "    float c = floor(code + 0.5), face = floor(c / 100.0), colour = c - face * 100.0;\n"
    "    vec3 light = colours[int(colour)];\n"
    "    if (face < 0.5) {\n"
    // The original's shadow: its own pixels, in the darkest shade of what is below the ship.
    "        float under = ship.y - at.y, size = floor(max(under, 0.0) / 5.0);\n"
    "        vec2 p = floor((gl_FragCoord.xy - shadow) / shadow_size * vec2(1.0, -1.0) + vec2(14.4, 3.6));\n"
    "        if (under > -1.5 && size < 4.5 && p.x >= 0.0 && p.x < 29.0 && p.y >= 0.0 && p.y < 9.0\n"
    "            && texture2D(sprites, (p + vec2(size * 29.0, 24.0) + 0.5) / vec2(406.0, 33.0)).a > 0.5)\n"
    "            light = colours[int(colour > 60.5 ? 64.0 : colour + 45.0)];\n"
    "    } else if (face > 3.5) light *= 0.72 + 0.28 * clamp(at.y / 24.0, 0.0, 1.0);\n"
    "    gl_FragColor = vec4(mix(light, space(gl_FragCoord.xy), smoothstep(fog.x, fog.y, ahead)), 1.0);\n"
    "}\n";

// The ship and the explosion are flat pictures that face the viewer, like the
// karts and sprites of their time. corner is in the picture's pixels from its middle.
static const char sprite_vertex[] =
    "attribute vec4 a0; uniform vec3 middle; uniform vec2 cell, grid; uniform float nearer, usual; varying vec2 uv;\n"
    "void main() {\n"
    "    vec4 c = place(middle), front = place(middle - vec3(0.0, 0.0, nearer));\n"
    "    float size = usual / c.w;\n"
    "    if (usual == 0.0 || abs(size - 1.0) < 0.15) size = 1.0;\n"            // no resizing while it hardly matters: the pixels stay whole
    "    vec2 p = floor(c.xy / c.w * grid * 0.5 + 0.5) / (grid * 0.5);\n"
    "    gl_Position = vec4(p + a0.xy * cell * size, clamp(front.z / front.w, -0.9999, 0.9999), 1.0);\n"
    "    uv = a0.zw;\n"
    "}\n";
static const char sprite_fragment[] =
    "uniform sampler2D picture; varying vec2 uv;\n"
    "void main() {\n"
    "    vec4 c = texture2D(picture, uv);\n"
    "    if (c.a < 0.5) discard;\n"
    "    gl_FragColor = vec4(c.rgb, 1.0);\n"
    "}\n";

static const char bar_fragment[] =
    "uniform float done; varying vec2 uv;\n"
    "void main() {\n"
    "    float edge = abs(uv.y);\n"
    "    vec3 c = uv.x * 0.5 + 0.5 < done ? vec3(0.55, 0.12, 0.55) : vec3(0.28, 0.0, 0.27);\n"
    "    gl_FragColor = vec4(edge > 0.5 ? vec3(0.02, 0.03, 0.08) : c, edge > 0.5 ? 0.55 : 0.95);\n"
    "}\n";

static const char dash_vertex[] =               // a0: x and y in the original's pixels, how near it is, and what covers what
    "attribute vec4 a0, a1; uniform float aside; varying vec4 colour;\n"
    "void main() {\n"
    "    gl_Position = vec4((a0.x + aside - 160.0) / half_width, 1.0 - a0.y / 100.0, -0.5 * a0.z - a0.w * 0.0001, 1.0);\n"
    "    colour = a1;\n"
    "}\n";
static const char dash_fragment[] = "varying vec4 colour; uniform float solid; void main() { gl_FragColor = vec4(colour.rgb, colour.a * solid); }\n";

typedef enum { P_SPACE, P_PICTURE, P_ROAD, P_SPRITE, P_BAR, P_DASH, PROGRAMS } Program;
static GLuint programs[PROGRAMS], current;

// The shaders are written for OpenGL 2.1. These lines let OpenGL ES 3 read them too.
static const char es_vertex[] = "#version 300 es\n#define attribute in\n#define varying out\n";
static const char es_fragment[] =
    "#version 300 es\nprecision highp float;\n#define varying in\n#define texture2D texture\n#define gl_FragColor colour_out\nout vec4 colour_out;\n";

static GLuint shader(GLenum type, const char *a, const char *b, const char *c) {
    const char *text[] = {!es ? "#version 120\n" : type == GL_VERTEX_SHADER ? es_vertex : es_fragment, a, b, c};
    GLuint s = glCreateShader_(type);
    glShaderSource_(s, 4, text, NULL);
    glCompileShader_(s);
    GLint ok;
    glGetShaderiv_(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024] = ""; glGetShaderInfoLog_(s, sizeof log, NULL, log); SDL_Log("Shader: %s", log); }
    return s;
}

static int build(Program i, const char *vertex, const char *more, const char *fragment) {
    GLuint p = programs[i] = glCreateProgram_();
    glAttachShader_(p, shader(GL_VERTEX_SHADER, place_code, vertex, ""));
    glAttachShader_(p, shader(GL_FRAGMENT_SHADER, "uniform float classic;\n", more, fragment));
    glBindAttribLocation_(p, 0, "a0");
    glBindAttribLocation_(p, 1, "a1");
    glBindAttribLocation_(p, 2, "a2");
    glLinkProgram_(p);
    GLint ok;
    glGetProgramiv_(p, GL_LINK_STATUS, &ok);
    return ok;
}

static void use(Program p) { glUseProgram_(current = programs[p]); }
static GLint at(const char *name) { return glGetUniformLocation_(current, name); }

// ---- Vertices ----------------------------------------------------------------

typedef struct { float v[4]; } RoadVertex;

static GLuint road_buffer, stream;
static RoadVertex *mesh;
static int mesh_count, mesh_room, first_vertex[ROAD_ROWS + 1];
static Road road;

enum { TOP, SIDE = 100, FRONT = 200, OUTSIDE = 300, INSIDE = 400 };

static void quad(int code, const float p[4][3]) {
    static const int order[6] = {0, 1, 2, 2, 3, 0};
    if (mesh_count + 6 > mesh_room) {
        mesh_room = mesh_room ? mesh_room * 2 : 8192;
        mesh = SDL_realloc(mesh, mesh_room * sizeof *mesh);
        if (!mesh) fatal("Not enough memory for the road");
    }
    for (int i = 0; i < 6; i++) mesh[mesh_count++] = (RoadVertex){{p[order[i]][0], p[order[i]][1], p[order[i]][2], (float)code}};
}

static int kind(int row, int column) {
    if (row < 0 || row >= road.length || column < 0 || column >= ROAD_COLUMNS) return 0;
    int k = road.cells[row][column] >> 8 & 15;
    return k > 5 ? 0 : k;
}
static int ground(int row, int column) { return row < 0 || row >= road.length || column < 0 || column >= ROAD_COLUMNS ? 0 : road.cells[row][column] & 15; }
static float top_of(int row, int column) { static const float tops[] = {0, 0, 20, 20, 40, 40}; return tops[kind(row, column)]; }

static void box(int row, int column, float low, float high, int top, int front, int right, int left, const int draw[3]) {
    float a = (column - 3.5f) * COLUMN, b = a + COLUMN, z = row, y = z + 1;
    quad(TOP + top, (float[4][3]){{a, high, z}, {b, high, z}, {b, high, y}, {a, high, y}});
    if (draw[0]) quad(FRONT + front, (float[4][3]){{a, low, z}, {b, low, z}, {b, high, z}, {a, high, z}});
    if (draw[1]) quad(SIDE + left, (float[4][3]){{a, low, z}, {a, high, z}, {a, high, y}, {a, low, y}});
    if (draw[2]) quad(SIDE + right, (float[4][3]){{b, low, z}, {b, high, z}, {b, high, y}, {b, low, y}});
}

enum { ARC = 24 };
static void arc(float radius, float middle, int i, float *x, float *y) {
    float a = SDL_PI_F * i / ARC;
    *x = middle + SDL_cosf(a) * radius;
    *y = SDL_sinf(a) * radius / TALL;
}

static void tunnel(int row, int column, float radius, int inside) {
    float middle = (column - 3) * COLUMN;
    for (int i = 0; i < ARC; i++) {
        float x, y, u, v;
        arc(radius, middle, i, &x, &y);
        arc(radius, middle, i + 1, &u, &v);
        int c = inside ? INSIDE + 65 : OUTSIDE + 71 - i * 6 / ARC;
        quad(c, (float[4][3]){{x, y, row}, {u, v, row}, {u, v, row + 1}, {x, y, row + 1}});
    }
}

static void tunnel_mouth(int row, int column, float high, int solid) {      // solid: cut from a block
    float middle = (column - 3) * COLUMN;
    for (int i = 0; i < ARC; i++) {
        float x, y, u, v, p, q, r, s;
        arc(20, middle, i, &x, &y);
        arc(20, middle, i + 1, &u, &v);
        if (solid) { p = x; r = u; q = s = high; } else { arc(23, middle, i, &p, &q); arc(23, middle, i + 1, &r, &s); }
        quad(FRONT + (solid ? 62 : 71), (float[4][3]){{x, y, row}, {u, v, row}, {r, s, row}, {p, q, row}});
    }
    if (solid) for (int k = -1; k <= 1; k += 2) {
        float a = middle + k * 20, b = middle + k * 23;
        quad(FRONT + 62, (float[4][3]){{a, 0, row}, {b, 0, row}, {b, high, row}, {a, high, row}});
    }
}

static void build_road(void) {
    mesh_count = 0;
    for (int row = 0; row < road.length; row++) {
        first_vertex[row] = mesh_count;
        for (int c = 0; c < ROAD_COLUMNS; c++) {
            int k = kind(row, c), g = ground(row, c), t = road.cells[row][c] >> 4 & 15;
            float high = top_of(row, c);
            if (g) {                            // its underside is seen when falling
                float a = (c - 3.5f) * COLUMN, b = a + COLUMN;
                quad(FRONT + g + 45, (float[4][3]){{a, -8, row}, {b, -8, row}, {b, -8, row + 1}, {a, -8, row + 1}});
            }
            if (g) box(row, c, -8, 0, g, g + 15, g + 30, g + 45, (int[3]){!ground(row - 1, c), !ground(row, c - 1), !ground(row, c + 1)});
            if (high) {
                int hollow = k & 1, open = top_of(row - 1, c) < high || !(kind(row - 1, c) & 1);
                box(row, c, 0, high, t ? t : 61, 62, 63, 64, (int[3]){!hollow && top_of(row - 1, c) < high, top_of(row, c - 1) < high, top_of(row, c + 1) < high});
                if (hollow) tunnel(row, c, 20, 1);
                if (hollow && open) tunnel_mouth(row, c, high, 1);
            } else if (k == 1) {
                tunnel(row, c, 20, 1);
                tunnel(row, c, 23, 0);
                if (kind(row - 1, c) != 1) tunnel_mouth(row, c, 0, 0);
            }
        }
    }
    for (int row = road.length; row <= ROAD_ROWS; row++) first_vertex[row] = mesh_count;
    glBindBuffer_(GL_ARRAY_BUFFER, road_buffer);
    glBufferData_(GL_ARRAY_BUFFER, mesh_count * sizeof *mesh, mesh, GL_STATIC_DRAW);
}

// ---- The ship ----------------------------------------------------------------

// Its drawings: seen from the chase view or the classic one, in 13 turns, with
// the nose at 5 heights and leaning 3 ways. A thread draws them when they
// are first wanted, and any that isn't there yet is drawn when it is needed.
enum { TURNS = 6, NOSES = 2, LEANS = 1, DRAWINGS = 2 * (2 * TURNS + 1) * (2 * NOSES + 1) * (2 * LEANS + 1) };
static const float TURN = 0.13f, NOSE = 0.15f, LEAN = 0.16f, CHASE_SIZE = 0.776f, CHASE_ABOVE = 0.3f, CLASSIC_ABOVE = 0.24f;
static u32 drawings[DRAWINGS][SPRITE_HIGH * SPRITE_WIDE];
static SDL_AtomicInt drawn[DRAWINGS];

static void draw_drawing(int i, u32 *out) {
    int lean = i % (2 * LEANS + 1) - LEANS, nose = i / (2 * LEANS + 1) % (2 * NOSES + 1) - NOSES;
    int turn = i / (2 * LEANS + 1) / (2 * NOSES + 1) % (2 * TURNS + 1) - TURNS, chase = i >= DRAWINGS / 2;
    ship_sprite(chase ? CHASE_ABOVE : CLASSIC_ABOVE, turn * TURN, nose * NOSE, lean * LEAN, chase ? CHASE_SIZE : 1, out);
}

static int SDLCALL draw_drawings(void *unused) {
    (void)unused;
    for (int i = 0; i < DRAWINGS; i++) { draw_drawing(i, drawings[i]); SDL_SetAtomicInt(&drawn[i], 1); }
    return 0;
}

static int step_of(float x, float size, int most) { return SDL_clamp((int)SDL_floorf(x / size + 0.5f), -most, most); }

// ---- Drawing -----------------------------------------------------------------

static void send(const void *data, int count, size_t size) {
    glBindBuffer_(GL_ARRAY_BUFFER, stream);
    glBufferData_(GL_ARRAY_BUFFER, count * size, data, GL_STREAM_DRAW);
}

static GLuint dash_buffer;
static int dash_count, dash_dial;
static GLuint original_texture, ship_texture, sprite_texture, scene_texture, dash_texture, font_texture;

static void upload(GLuint t, int w, int h, const void *rgba, int smooth) {
    glBindTexture_(GL_TEXTURE_2D, t);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (es) {                                   // it doesn't take BGRA, but can swap the two when it reads them
        glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
        glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    }
    glTexImage2D_(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, es ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, rgba);
}

static void screen_quads(const float (*v)[4], int count) {
    send(v, count, sizeof *v);
    glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glDrawArrays_(GL_TRIANGLES, 0, count);
}

static const float whole_screen[6][4] = {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}};

// A rectangle in units of the original's 200 lines (but square), x from the middle, y from the top.
static float wide_half;             // from the middle to the edge of the screen
#define SCREEN_HIGH 240.f
static int add_quad(float (*v)[4], int n, float x, float y, float w, float h, float u0, float v0, float u1, float v1) {
    static const int order[6] = {0, 1, 2, 2, 3, 0};
    float p[4][4] = {{x, y, u0, v0}, {x + w, y, u1, v0}, {x + w, y + h, u1, v1}, {x, y + h, u0, v1}};
    for (int i = 0; i < 6; i++) {
        float *o = v[n + i], *q = p[order[i]];
        o[0] = q[0] / wide_half; o[1] = 1 - q[1] / SCREEN_HIGH * 2; o[2] = q[2]; o[3] = q[3];
    }
    return n + 6;
}

static void words(const char *text, float x, float y, float r, float g, float b) {
    float v[32 * 6][4];
    int n = 0;
    for (; *text && n < 32 * 6; text++, x += 8) {
        int c = *text & 127;
        n = add_quad(v, n, x, y, 8, 8 * TALL, (c % 16) / 16.f, (c / 16) / 8.f, (c % 16 + 1) / 16.f, (c / 16 + 1) / 8.f);
    }
    use(P_PICTURE);
    glBindTexture_(GL_TEXTURE_2D, font_texture);
    glUniform2f_(at("picture_size"), 128, 64);
    glUniform2f_(at("pixel"), width / wide_half / 2, height * TALL / SCREEN_HIGH);
    glUniform4f_(at("tint"), r, g, b, 1);
    screen_quads(v, n);
}

static void build_dash(void) {
    static Road last;
    enum { FROM = 125 };
    if (dash_count && !memcmp(last.colours, road.colours, sizeof road.colours) && !memcmp(last.scene[FROM], road.scene[FROM], (SCREEN_H - FROM) * SCREEN_W)) return;
    last = road;
    const DashVertex *all;
    dash_count = dash_build(&road, &all, &dash_dial);
    glBindBuffer_(GL_ARRAY_BUFFER, dash_buffer);
    glBufferData_(GL_ARRAY_BUFFER, dash_count * sizeof *all, all, GL_STATIC_DRAW);
}

static void draw_words(void) {                  // "Road Completed" and the like, from the original's picture
    static u32 px[SCREEN_W * SCREEN_H];
    float v[6][4];
    host_dashboard(px);
    memset(px + SEEN_THROUGH * SCREEN_W, 0, (SCREEN_H - SEEN_THROUGH) * SCREEN_W * sizeof *px);
    upload(dash_texture, SCREEN_W, SCREEN_H, px, 1);
    use(P_PICTURE);
    glUniform2f_(at("picture_size"), SCREEN_W, SCREEN_H);
    glUniform2f_(at("pixel"), width / wide_half / 2, height * TALL / SCREEN_HIGH);
    glUniform4f_(at("tint"), 1, 1, 1, 1);
    float bottom = SEEN_THROUGH / (float)SCREEN_H;
    screen_quads(v, add_quad(v, 0, -160, 0, 320, SCREEN_HIGH * bottom, 0, 0, 1, bottom));
}

static void draw_dash(int whole) {               // or only the dial, in the right corner
    static u8 shown[SCREEN_W * SCREEN_H];
    const DashVertex *live;
    host_shown(shown);
    int dial, count = dash_live(&road, shown, &live, &dial);
    if (!whole) count = dial;
    glClear_(GL_DEPTH_BUFFER_BIT);
    glEnable_(GL_DEPTH_TEST);
    glDepthFunc_(GL_LEQUAL);
    use(P_DASH);
    glUniform1f_(at("half_width"), wide_half);
    glUniform1f_(at("aside"), whole ? 0 : SDL_floorf(wide_half) + 160 - 46 - 162);
    glEnableVertexAttribArray_(1);
    // Alone on the road the dial is see-through, its readings less so. First find what is in front, so that only that shows.
    for (int pass = whole; pass < 2; pass++) {
        glColorMask_(pass, pass, pass, pass);
        for (int moving = 0; moving < 2; moving++) {
            if (moving) send(live, count, sizeof *live);
            else glBindBuffer_(GL_ARRAY_BUFFER, dash_buffer);
            glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, sizeof *live, NULL);
            glVertexAttribPointer_(1, 4, GL_FLOAT, GL_FALSE, sizeof *live, (void *)offsetof(DashVertex, colour));
            glUniform1f_(at("solid"), whole ? 1 : moving ? 0.75f : 0.4f);
            int from = moving || whole ? 0 : dash_dial;
            glDrawArrays_(GL_TRIANGLES, from, moving ? count : dash_count - from);
        }
    }
    glDepthFunc_(GL_LESS);
    glDisableVertexAttribArray_(1);
    glDisable_(GL_DEPTH_TEST);
}

static void legible(const char *text, float x, float y, float r, float g, float b) {     // also in front of snow
    words(text, x + 1, y + TALL, 0, 0, 0.1f);
    words(text, x, y, r, g, b);
}

static void draw_instruments(const Step *s) {
    float v[6][4], y = SCREEN_HIGH - 14 * TALL, x = SDL_floorf(wide_half) - 94;      // left of the dial
    char text[24];
    use(P_BAR);
    glUniform1f_(at("done"), (float)(s->z - 3) / SDL_max(road.length - 3, 1));
    add_quad(v, 0, -70, 6 * TALL, 140, 4 * TALL, -1, -1, 1, 1);
    screen_quads((const float (*)[4])v, 6);
    SDL_snprintf(text, sizeof text, "GRAVITY %d", road.gravity);
    legible(text, x - 8 * SDL_strlen(text), y, 0.75f, 0.8f, 0.9f);
    if (s->jump_help) legible("JUMP-O MASTER", x - 8 * 13, y - 10 * TALL, 0.5f, 1, 0.6f);
}

static void look(float *m, float ex, float ey, float ez, float pitch, float high, float aspect) {
    // Projection * pitch * move, column by column. Only what is needed: the camera looks along the road.
    float f = 1 / SDL_tanf(high * SDL_PI_F / 360), n = 2, r = ROW * (ROAD_AHEAD + 8), c = SDL_cosf(pitch), s = SDL_sinf(pitch);
    float view[3][4] = {{1, 0, 0, -ex}, {0, c, s, -ey * c - ez * s}, {0, -s, c, ey * s - ez * c}}, t[4][4];
    for (int k = 0; k < 4; k++) {
        float x = view[0][k], y = view[1][k], z = view[2][k], w = k == 3;
        t[0][k] = x * f / aspect;
        t[1][k] = y * f;
        t[2][k] = z * (r + n) / (n - r) + w * 2 * r * n / (n - r);
        t[3][k] = -z;
    }
    for (int row = 0; row < 4; row++) for (int k = 0; k < 4; k++) m[k * 4 + row] = t[row][k];
}

static float mix(float a, float b, float t) { return a + (b - a) * t; }

static void set_common(Program p, int classic, const float *camera, const float *map) {
    use(p);
    glUniform1f_(at("classic"), classic);
    glUniform1f_(at("half_width"), wide_half);
    glUniformMatrix4fv_(at("camera"), 1, GL_FALSE, camera);
    glUniform4f_(at("scene_map"), map[0], map[1], map[2], map[3]);
    glUniform2f_(at("screen_size"), width, height);
}

static void draw_sprite(GLuint picture, float left, float top, float right, float bottom, const float *uv, const float *middle, float nearer, float usual, float scale) {
    const float v[6][4] = {{left, bottom, uv[0], uv[3]}, {right, bottom, uv[2], uv[3]}, {right, top, uv[2], uv[1]}, {right, top, uv[2], uv[1]}, {left, top, uv[0], uv[1]}, {left, bottom, uv[0], uv[3]}};
    use(P_SPRITE);
    glBindTexture_(GL_TEXTURE_2D, picture);
    glUniform3f_(at("middle"), middle[0], middle[1], middle[2]);
    glUniform2f_(at("cell"), scale / wide_half, scale / 100);        // one of the original's pixels
    glUniform2f_(at("grid"), width, height);
    glUniform1f_(at("nearer"), nearer);
    glUniform1f_(at("usual"), usual);
    send(v, 6, sizeof *v);
    glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glDrawArrays_(GL_TRIANGLES, 0, 6);
}

static void draw_ship(int chase, float turn, float nose, float lean, int flame, const float *middle, float nearer, float usual) {
    static u32 made[SPRITE_HIGH * SPRITE_WIDE], shown[SPRITE_HIGH * SPRITE_WIDE];
    static int have = -1, have_flame;
    int i = ((chase * (2 * TURNS + 1) + step_of(turn, TURN, TURNS) + TURNS) * (2 * NOSES + 1) + step_of(nose, NOSE, NOSES) + NOSES) * (2 * LEANS + 1) + step_of(lean, LEAN, LEANS) + LEANS;
    if (i != have || flame != have_flame) {
        const u32 *drawing = drawings[i];
        if (!SDL_GetAtomicInt(&drawn[i])) {
            if (i != have) draw_drawing(i, made);
            drawing = made;
        }
        ship_flames(drawing, flame, shown);
        upload(ship_texture, SPRITE_WIDE, SPRITE_HIGH, shown, 0);
        have = i;
        have_flame = flame;
    }
    static const float all[4] = {0, 0, 1, 1};
    draw_sprite(ship_texture, -SPRITE_WIDE / 2, SPRITE_HIGH / 2, SPRITE_WIDE / 2, -SPRITE_HIGH / 2, all, middle, nearer, usual, 1);
}

// The original's own picture of the ship.
static void draw_original(int picture, const float *middle, float nearer, float usual) {
    static int have, have_road;
    if (picture != have || road.id != have_road) {
        static u32 px[SHIP_HIGH][SHIP_WIDE];
        for (int y = 0; y < SHIP_HIGH; y++) for (int x = 0; x < SHIP_WIDE; x++) {
            int i = road.ship[picture][y][x];
            const u8 *c = road.colours[i];
            px[y][x] = i ? 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2] : 0;
        }
        upload(original_texture, SHIP_WIDE, SHIP_HIGH, px, 0);
        have = picture;
        have_road = road.id;
    }
    static const float all[4] = {0, 0, 1, 1};
    draw_sprite(original_texture, -SHIP_WIDE / 2, SHIP_HIGH / 2, SHIP_WIDE - SHIP_WIDE / 2, -SHIP_HIGH / 2, all, middle, nearer, usual, 1);
}

// The original's own explosion, pixel for pixel, in front of everything: also
// of the block that was hit.
static void draw_blast(int frame, const float *middle, float usual, float scale) {
    const float uv[4] = {frame / (float)BLAST_FRAMES, 0, (frame + 1) / (float)BLAST_FRAMES, SHIP_HIGH / (float)(SHIP_HIGH + SHADOW_LONG)};
    glDisable_(GL_DEPTH_TEST);
    draw_sprite(sprite_texture, -SHIP_WIDE / 2, SHIP_HIGH / 2, SHIP_WIDE - SHIP_WIDE / 2, -SHIP_HIGH / 2, uv, middle, 0, usual, scale);
    glEnable_(GL_DEPTH_TEST);
}

static int is_pipe(int row, int column) { return kind(row, column) & 1; }
static int column_at(float x) { return (int)SDL_floorf(x / COLUMN + 3.5f); }

// The colour of the ground, block or pipe that a point is inside of, or -1.
static int inside_of(float x, float y, float z) {
    int row = (int)SDL_floorf(z), column = column_at(x), k = kind(row, column), g = ground(row, column);
    if (g && y > -10 && y < 2) return g + 15;
    float from_middle = SDL_sqrtf(SDL_powf(x - (column - 3) * COLUMN, 2) + y * TALL * y * TALL);
    if (!k || y < 0 || ((k & 1) && from_middle < 20)) return -1;
    if (k == 1) return from_middle < 23 ? 65 : -1;
    return y < top_of(row, column) + 2 ? 62 : -1;
}

// What stands on the road in these rows, over everything else.
static void draw_covering(int from, int to) {
    use(P_ROAD);
    glUniform1f_(at("covering"), 1);
    glBindTexture_(GL_TEXTURE_2D, scene_texture);
    glClear_(GL_DEPTH_BUFFER_BIT);
    glBindBuffer_(GL_ARRAY_BUFFER, road_buffer);
    glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    if (to > from) glDrawArrays_(GL_TRIANGLES, first_vertex[from], first_vertex[to] - first_vertex[from]);
}

// Lets the ship be drawn only where the pipe's opening is on the screen.
static void draw_opening(int row, int column) {
    float v[3 * (ARC + 2)][4], middle = (column - 3) * COLUMN;
    int n = 0;
    #define POINT(px, py) do { v[n][0] = px; v[n][1] = py; v[n][2] = row; v[n++][3] = TOP; } while (0)
    for (int i = 0; i < ARC; i++) {
        float x, y, p, q;
        arc(20, middle, i, &x, &y);
        arc(20, middle, i + 1, &p, &q);
        POINT(middle, 0); POINT(x, y); POINT(p, q);
    }
    POINT(middle - 20, 0); POINT(middle + 20, 0); POINT(middle + 20, -6);        // the ship's lowest pixels hang over the edge
    POINT(middle - 20, 0); POINT(middle + 20, -6); POINT(middle - 20, -6);
    #undef POINT
    use(P_ROAD);
    glClear_(GL_DEPTH_BUFFER_BIT);
    glColorMask_(0, 0, 0, 0);
    screen_quads((const float (*)[4])v, n);
    glColorMask_(1, 1, 1, 1);
}

static void cover_screen(float r, float g, float b, float a) {
    float v[6][4];
    use(P_PICTURE);
    glBindTexture_(GL_TEXTURE_2D, font_texture);    // its letter 0 is a plain area
    glUniform2f_(at("picture_size"), 128, 64);
    glUniform2f_(at("pixel"), 1, 1);
    glUniform4f_(at("tint"), r, g, b, a);
    for (int i = 0; i < 6; i++) { v[i][0] = whole_screen[i][0]; v[i][1] = whole_screen[i][1]; v[i][2] = 0.5f / 128 + 1e-4f * v[i][0]; v[i][3] = 0.5f / 64; }
    screen_quads((const float (*)[4])v, 6);
}

// The chase view's camera: behind the ship, not far above the blocks.
// The original's pictures of the ship are smaller, so for them it is further away.
static const float CHASE_HIGH[SHIP_COUNT] = {56, 70}, CHASE_BACK[SHIP_COUNT] = {150, 199}, CHASE_DOWN = 0.04f;

static void draw_scene(int view, const Step *a, const Step *b, float light) {
    static const int flicker[4] = {0, 1, 2, 1};
    static double last_time;
    static float bank, nose, lift;
    double now = plat_time(), passed = SDL_clamp(now - last_time, 0, 0.1);
    float t = SDL_clamp((float)((now - b->time) * 36), 0, 1), aspect = wide_half / SCREEN_HIGH * 2;
    last_time = now;
    Step s = *b;
    s.z = a->z + (b->z - a->z) * t;
    s.x = mix(a->x, b->x, t);
    s.y = mix(a->y, b->y, t);
    s.speed = mix(a->speed, b->speed, t);
    int classic = view == VIEW_CLASSIC, cockpit = view == VIEW_COCKPIT;
    int engines = !s.burst && s.state != SHIP_NO_FUEL && s.state != SHIP_NO_AIR;

    float follow = 1 - SDL_expf(-(float)passed * 12);
    bank += (SDL_clamp((b->x - a->x) * 0.11f, -0.45f, 0.45f) - bank) * follow;
    nose += (SDL_clamp((b->y - a->y) * 0.05f, -0.3f, 0.3f) - nose) * follow;
    float above = SDL_max(s.y, -30);
    lift += (above - lift) * (1 - SDL_expf(-(float)passed * 7));

    int original = cfg.ship == SHIP_ORIGINAL;
    int hud = cfg.hud ? cfg.hud : view == VIEW_CHASE ? HUD_DIAL : HUD_FULL;
    float camera[16], map[4], high = CHASE_HIGH[original], back = CHASE_BACK[original];
    if (cockpit) look(camera, s.x, (s.y + 13) * TALL, 6, -0.17f, 62, aspect);
    else look(camera, s.x * 0.82f, SDL_max(high + lift * 0.45f, 51), back, -CHASE_DOWN, 58, aspect);
    if (view == VIEW_CHASE && hud == HUD_FULL) for (int k = 0; k < 4; k++) camera[k * 4 + 1] += 0.45f * camera[k * 4 + 3];     // up, out from behind the dashboard
    // The picture covers the screen; the original's 4:3 part stays where it was in the classic view.
    float across = wide_half / 160, picture = SEEN_THROUGH * TALL;
    float zoom = (classic || cockpit) && hud == HUD_FULL ? SDL_max(across, 1) : SDL_max(across * 1.05f, SCREEN_HIGH / picture * 1.02f);
    map[0] = across / zoom;
    map[1] = -SCREEN_HIGH / picture / zoom;
    map[2] = 0.5f - map[0] / 2 + (classic ? 0 : SDL_clamp(s.x / 161 * (1 - map[0]) * 0.4f, -(1 - map[0]) / 2, (1 - map[0]) / 2));
    map[3] = -map[1];
    if ((classic || cockpit) && hud == HUD_FULL) map[3] = -map[1] + (1 - 1 / zoom) * 0.35f;

    glViewport_(0, 0, width, height);
    glDisable_(GL_BLEND);
    glDisable_(GL_DEPTH_TEST);
    glClear_(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnableVertexAttribArray_(0);
    glActiveTexture_(GL_TEXTURE0);
    glBindTexture_(GL_TEXTURE_2D, scene_texture);
    set_common(P_SPACE, classic, camera, map);
    screen_quads(whole_screen, 6);

    // Where the middle of the ship is. The original drew its tail at the place that counts.
    float middle[3] = {s.x, s.y + (classic ? 7.5f : 4.2f), classic ? 0 : -14 / ROW};
    int drawing = b->picture >= BLAST_FRAMES && b->picture < SHIP_PICTURES ? b->picture - BLAST_FRAMES : 3 * 9, place = drawing / 9;
    if (original) {
        static const float aside[7] = {-1, -1, -1, 0, 1, 2, 4};         // the original moves it by this
        if (classic) middle[0] += aside[place];
        else drawing += (3 - place) * 9;        // seen from behind
        middle[1] = s.y + (classic ? 13 : 10);
    }

    glEnable_(GL_DEPTH_TEST);
    set_common(P_ROAD, classic, camera, map);
    float colours[72][3];
    for (int i = 0; i < 72; i++) for (int k = 0; k < 3; k++) colours[i][k] = road.colours[i][k] / 255.f;
    glUniform3fv_(at("colours"), 72, colours[0]);
    glUniform1f_(at("ship_z"), (float)s.z);
    if (s.burst || b->finished || cockpit || s.y < -8) glUniform3f_(at("ship"), 0, -1e4f, 0);
    else glUniform3f_(at("ship"), s.x, s.y, classic ? 0.15f : -0.17f);
    glUniform2f_(at("fog"), classic ? 6.6f : ROAD_AHEAD * 0.55f, classic ? 7.9f : ROAD_AHEAD - 1);
    glActiveTexture_(GL_TEXTURE0 + 1);
    glBindTexture_(GL_TEXTURE_2D, sprite_texture);
    glActiveTexture_(GL_TEXTURE0);
    glUniform1i_(at("sprites"), 1);
    glUniform1f_(at("covering"), 0);
    glUniform3f_(at("middle"), middle[0], middle[1], middle[2]);
    glUniform2f_(at("grid"), width, height);
    glUniform1f_(at("shadow_size"), height / 200.f / (classic || original ? 1 : CHASE_SIZE));
    int from = SDL_clamp((int)s.z - 2, 0, ROAD_ROWS), to = SDL_clamp((int)s.z + (classic ? 8 : ROAD_AHEAD), from, ROAD_ROWS);
    glBindBuffer_(GL_ARRAY_BUFFER, road_buffer);
    glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glDrawArrays_(GL_TRIANGLES, first_vertex[from], first_vertex[to] - first_vertex[from]);

    // How large things are at the ship.
    set_common(P_SPRITE, classic, camera, map);
    float usual = classic ? 1 : (back + 14) * SDL_cosf(CHASE_DOWN) + (high - 5) * SDL_sinf(CHASE_DOWN);
    if (!s.burst && !cockpit && !b->finished) {      // after the end the original doesn't show it either
        // It shows the side that the viewer would see from the middle of the road, and turns where it is steered.
        float seen = classic ? -s.x * 0.0033f : -s.x * 0.001f;
        int flame = engines ? flicker[(int)(now * 36) % 4] : -1, row = (int)SDL_floor(s.z + 0.2), column = column_at(s.x), low = s.y > -4 && s.y < 10;
        int in_pipe = low && is_pipe(row, column) && SDL_fabsf(s.x - (column - 3) * COLUMN) < 9, left_pipe = low && !in_pipe && (is_pipe(row - 1, column) || is_pipe(row - 2, column));
        if (in_pipe) {                          // seen only through the opening behind it
            while (is_pipe(row - 1, column)) row--;
            draw_opening(row, column);
            set_common(P_SPRITE, classic, camera, map);
            glDepthFunc_(GL_GREATER);
        } else if (left_pipe) row = is_pipe(row - 1, column) ? row : row - 1;
        if (original) {
            draw_original(BLAST_FRAMES + drawing, middle, in_pipe ? -1 : 0.25f, usual);
        } else draw_ship(!classic, seen + bank * 0.95f, nose, bank * 0.55f, flame, middle, in_pipe ? -1 : 0.25f, usual);
        glDepthFunc_(GL_LESS);
        if (in_pipe || left_pipe) draw_covering(from, SDL_max(row, from));
        set_common(P_SPRITE, classic, camera, map);
    }
    if (cockpit) {                              // passing through something fills the view with its colour
        int colour = -1;
        for (int i = 0; i < 6 && colour < 0; i++) colour = inside_of(s.x + (i % 3 - 1) * 2.2f, s.y + 13, (float)s.z + (i / 3 * 3 - 6) / ROW);
        glDisable_(GL_DEPTH_TEST);
        if (colour >= 0) cover_screen(colours[colour][0], colours[colour][1], colours[colour][2], 1);
        glEnable_(GL_DEPTH_TEST);
        set_common(P_SPRITE, classic, camera, map);
    }
    int frame = b->burst / BLAST_STEPS;
    if (b->burst && frame < BLAST_FRAMES) {
        float at_blast[3] = {s.x, s.y + 13, cockpit ? 0.4f : classic ? 0 : -14 / ROW};
        draw_blast(frame, at_blast, cockpit ? 0 : usual, cockpit ? 4 : 1);
    }

    glDisable_(GL_DEPTH_TEST);
    glEnable_(GL_BLEND);
    glBlendFunc_(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (hud != HUD_NONE) draw_dash(hud == HUD_FULL);
    if (hud == HUD_DIAL) draw_instruments(&s);
    if (light < 1) cover_screen(0, 0, 0, 1 - light);     // the game fades by changing its colours
    draw_words();                              // their colours have faded already
    glDisable_(GL_BLEND);
    glDisableVertexAttribArray_(0);
}

// ---- Set-up -------------------------------------------------------------------

static int make_target(int w, int h, int smooth) {
    static int was_smooth;
    if (shown_texture && width == w && height == h && smooth == was_smooth) return 1;
    was_smooth = smooth;
    if (shown_texture) SDL_DestroyTexture(shown_texture);
    SDL_PropertiesID p = SDL_CreateProperties();
    // The renderer makes the texture, which this context can then draw into.
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ABGR8888);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_TARGET);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
    shown_texture = SDL_CreateTextureWithProperties(renderer, p);
    SDL_DestroyProperties(p);
    if (!shown_texture) return 0;
    SDL_SetTextureBlendMode(shown_texture, SDL_BLENDMODE_NONE);
    shown_id = (GLuint)SDL_GetNumberProperty(SDL_GetTextureProperties(shown_texture), es ? SDL_PROP_TEXTURE_OPENGLES2_TEXTURE_NUMBER : SDL_PROP_TEXTURE_OPENGL_TEXTURE_NUMBER, 0);
    width = w;
    height = h;
    SDL_FlushRenderer(renderer);
    if (!shown_id || !SDL_GL_MakeCurrent(window, context)) return 0;
    if (!target) {
        glGenFramebuffers_(1, &target);
        glGenFramebuffers_(1, &multi_target);
        glGenRenderbuffers_(1, &multi_colour);
        glGenRenderbuffers_(1, &multi_depth);
        glGenFramebuffers_(1, &resolved);
        glGenRenderbuffers_(1, &resolved_colour);
    }
    GLint most = 0;
    glGetIntegerv_(GL_MAX_SAMPLES, &most);
    int samples = smooth ? SDL_min(most, SAMPLES) : 0;
    glBindRenderbuffer_(GL_RENDERBUFFER, multi_colour);
    glRenderbufferStorageMultisample_(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
    glBindRenderbuffer_(GL_RENDERBUFFER, multi_depth);
    glRenderbufferStorageMultisample_(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
    glBindFramebuffer_(GL_FRAMEBUFFER, multi_target);
    glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, multi_colour);
    glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, multi_depth);
    int ok = glCheckFramebufferStatus_(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (es && samples) {                        // it can't turn the picture over while it resolves the samples
        glBindRenderbuffer_(GL_RENDERBUFFER, resolved_colour);
        glRenderbufferStorageMultisample_(GL_RENDERBUFFER, 0, GL_RGBA8, w, h);
        glBindFramebuffer_(GL_FRAMEBUFFER, resolved);
        glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, resolved_colour);
    }
    two_steps = es && samples;
    glBindFramebuffer_(GL_FRAMEBUFFER, target);
    glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shown_id, 0);
    return ok && glCheckFramebufferStatus_(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static int set_up(void) {
#define X(type, name) if (!(gl##name##_ = (type)SDL_GL_GetProcAddress("gl" #name))) { SDL_Log("No 3D: gl" #name " is missing"); return 0; }
    GL_FUNCTIONS(X)
#undef X
    int ok = build(P_SPACE, screen_vertex, scene_code, space_fragment) & build(P_PICTURE, screen_vertex, "", picture_fragment)
           & build(P_ROAD, road_vertex, scene_code, road_fragment) & build(P_SPRITE, sprite_vertex, "", sprite_fragment)
           & build(P_BAR, screen_vertex, "", bar_fragment)
           & build(P_DASH, dash_vertex, "", dash_fragment);
    if (!ok) return 0;
    glGenBuffers_(1, &road_buffer);
    glGenBuffers_(1, &stream);
    glGenBuffers_(1, &dash_buffer);
    glGenTextures_(1, &scene_texture);
    glGenTextures_(1, &sprite_texture);
    glGenTextures_(1, &ship_texture);
    glGenTextures_(1, &original_texture);
    glGenTextures_(1, &dash_texture);
    glGenTextures_(1, &font_texture);
    static u32 font[64][128];
    for (int c = 0; c < 128; c++) for (int i = 0; i < 64; i++)
        if (font8x8_basic[c][i / 8] >> (i % 8) & 1) font[c / 16 * 8 + i / 8][c % 16 * 8 + i % 8] = 0xFFFFFFFF;
    font[0][0] = font[0][1] = font[1][0] = font[1][1] = 0xFFFFFFFF;     // letter 0: a plain area
    upload(font_texture, 128, 64, font, 1);
    return 1;
}

int view3d_init(SDL_Window *w, SDL_Renderer *r) {
    window = w;
    renderer = r;
    es = !SDL_strcmp(SDL_GetRendererName(r), "opengles2");
    if (!es && SDL_strcmp(SDL_GetRendererName(r), "opengl")) return 0;
    SDL_GLContext theirs = SDL_GL_GetCurrentContext();
    if (!theirs) return 0;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    if (es) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    }
    context = SDL_GL_CreateContext(w);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    if (!context) { SDL_Log("No 3D: %s", SDL_GetError()); return 0; }
    int ok = set_up();
    SDL_GL_MakeCurrent(w, theirs);
    if (!ok) { SDL_GL_DestroyContext(context); context = NULL; }
    return ok;
}

void view3d_reset(void) {
    if (shown_texture) SDL_DestroyTexture(shown_texture);
    shown_texture = NULL;
}

SDL_Texture *view3d_draw(int view, int w, int h, float shape, int smooth) {
    static int have;
    Step a, b;
    float light;
    int id = context ? host_road_steps(&a, &b, &light) : 0;
    if (!id || w < 16 || h < 16) return NULL;
    static int drawing;
    if (cfg.ship == SHIP_REDRAWN && !drawing) { drawing = 1; SDL_DetachThread(SDL_CreateThread(draw_drawings, "ship", NULL)); }
    SDL_GLContext theirs = SDL_GL_GetCurrentContext();
    int ok = make_target(w, h, smooth);
    if (ok) {
        SDL_FlushRenderer(renderer);
        SDL_GL_MakeCurrent(window, context);
        if (id != have) {
            static u32 scene[SEEN_THROUGH][SCREEN_W];
            host_road_info(&road);
            have = id;
            build_road();
            build_dash();
            for (int y = 0; y < SEEN_THROUGH; y++) for (int x = 0; x < SCREEN_W; x++) {
                const u8 *c = road.colours[road.scene[y][x]];
                scene[y][x] = 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2];
            }
            upload(scene_texture, SCREEN_W, SEEN_THROUGH, scene, 1);
            static u32 sprites[SHIP_HIGH + SHADOW_LONG][BLAST_FRAMES * SHIP_WIDE];
            for (int f = 0; f < BLAST_FRAMES; f++) for (int x = 0; x < SHIP_WIDE; x++) {
                for (int y = 0; y < SHIP_HIGH; y++) {
                    const u8 *c = road.colours[road.ship[f][y][x]];
                    sprites[y][f * SHIP_WIDE + x] = road.ship[f][y][x] ? 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2] : 0;
                }
                if (f < SHADOWS) for (int y = 0; y < SHADOW_LONG; y++) sprites[SHIP_HIGH + y][f * SHIP_WIDE + x] = road.shadow[f][y][x] ? 0xFFFFFFFF : 0;
            }
            upload(sprite_texture, BLAST_FRAMES * SHIP_WIDE, SHIP_HIGH + SHADOW_LONG, sprites, 0);
        }
        wide_half = SCREEN_HIGH / 2 * shape;
        glBindFramebuffer_(GL_FRAMEBUFFER, multi_target);
        draw_scene(view, &a, &b, light);
        glBindFramebuffer_(GL_READ_FRAMEBUFFER, multi_target);
        if (two_steps) {
            glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, resolved);
            glBlitFramebuffer_(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer_(GL_READ_FRAMEBUFFER, resolved);
        }
        glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, target);
        glBlitFramebuffer_(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);     // resolve the samples
        glFlush_();
    }
    SDL_GL_MakeCurrent(window, theirs);
    return ok ? shown_texture : NULL;
}
