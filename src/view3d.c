#include "view3d.h"
#include "host.h"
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
    X(PFN_Disable, Disable) X(PFN_BlendFunc, BlendFunc) X(PFN_DepthMask, DepthMask) X(PFN_DepthFunc, DepthFunc) \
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
static SDL_Texture *shown_texture;
static GLuint shown_id, target, multi_target, multi_colour, multi_depth;
static int width, height;

// ---- Shaders ---------------------------------------------------------------

static const char place_code[] =        // where a point is on the screen; z in rows from the ship
    "uniform mat4 camera;\n"
    "uniform float classic, half_width;\n"
    "vec4 place(vec3 p) {\n"
    // The original's own perspective, which ends the road after eight rows: a
    // tile's size on the screen is 1 at the ship and 0 at the horizon.
    "    if (classic > 0.5) {\n"
    "        float w = 0.7706 / (1.0 / (1.0 + 0.42 * clamp(p.z, -2.0, 7.95)) - 0.2294);\n"
    "        return vec4(p.x / half_width, w * 0.68 - (70.0 - p.y) / 100.0, w - 1.0, w);\n"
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
    "attribute vec4 a0; uniform float ship_z; varying vec3 at; varying float code, ahead;\n"
    "void main() { at = a0.xyz; code = a0.w; ahead = a0.z - ship_z; gl_Position = place(vec3(a0.xy, ahead)); }\n";
static const char road_fragment[] =
    "uniform vec3 colours[72]; uniform vec3 ship; uniform vec2 fog; uniform float time, flame;\n"
    "varying vec3 at; varying float code, ahead;\n"
    "void main() {\n"
    "    float c = floor(code + 0.5), face = floor(c / 100.0), colour = c - face * 100.0;\n"
    "    vec3 light = colours[int(colour)], sky = space(gl_FragCoord.xy);\n"
    "    if (face < 0.5) {\n"
    "        vec2 g = vec2(at.x / 46.0 + 0.5, at.z), w = fwidth(g), e = (0.5 - abs(fract(g) - 0.5)) / max(w, vec2(1e-4));\n"
    "        vec2 seam = (1.0 - smoothstep(0.6, 1.6, e)) * clamp(0.12 / max(w, vec2(1e-4)), 0.0, 1.0);\n"
    "        light *= 1.0 - 0.13 * max(seam.x, seam.y);\n"
    "        if (classic < 0.5) {\n"
    "            float row = fract(at.z), side = abs(fract(g.x) - 0.5);\n"
    // The ground that does something to the ship looks alive.
    "            if (colour == 10.0) light *= 1.0 + 0.35 * smoothstep(0.35, 0.5, abs(fract(row * 2.0 + side - time * 2.0) - 0.5));\n"
    "            if (colour == 2.0) light *= 1.0 - 0.25 * smoothstep(0.35, 0.5, abs(fract(row * 2.0 - side + time) - 0.5));\n"
    "            if (colour == 12.0) light *= 1.1 + 0.3 * sin(time * 6.0 + at.x * 0.07);\n"
    "            if (colour == 9.0) light *= 1.08 + 0.18 * sin(time * 3.0 - at.z * 3.0);\n"
    "            light += 0.08 * space(vec2(gl_FragCoord.x, screen_size.y * 1.15 - gl_FragCoord.y));\n"
    "        }\n"
    "        float under = ship.y - at.y;\n"
    "        if (under > -1.5) {\n"
    "            vec2 d = (vec2(at.x, ahead) - ship.xz) / vec2(14.0, 0.19) / (1.0 + max(under, 0.0) * 0.008);\n"
    "            light *= 1.0 - 0.6 * (1.0 - smoothstep(0.45, 1.1, length(d))) / (1.0 + max(under, 0.0) * 0.02);\n"
    "        }\n"
    "    } else if (face > 3.5) light *= 0.72 + 0.28 * clamp(at.y / 24.0, 0.0, 1.0);\n"
    "    vec3 d = (vec3(at.xy, ahead * 84.0) - vec3(ship.xy + vec2(0.0, 5.0), ship.z * 84.0 - 22.0)) / 34.0;\n"
    "    light += flame * vec3(0.42, 0.13, 0.03) / (1.0 + 4.0 * dot(d, d));\n"
    "    gl_FragColor = vec4(mix(light, sky, smoothstep(fog.x, fog.y, ahead)), 1.0);\n"
    "}\n";

static const char ship_vertex[] =
    "attribute vec4 a0, a1, a2; varying vec3 normal, colour; varying float glow;\n"
    "void main() { gl_Position = place(a0.xyz); normal = a1.xyz; colour = a2.rgb; glow = a2.a; }\n";
static const char ship_fragment[] =
    "uniform float solid; varying vec3 normal, colour; varying float glow;\n"
    "void main() {\n"
    "    vec3 n = normalize(normal);\n"
    "    float day = 0.42 + 0.62 * max(dot(n, normalize(vec3(-0.35, 0.8, 0.45))), 0.0) + 0.22 * max(-n.z, 0.0);\n"
    "    float shine = pow(max(dot(n, normalize(vec3(-0.25, 0.75, 0.6))), 0.0), 24.0) * 0.6;\n"
    "    gl_FragColor = vec4(mix(colour * day + shine, colour, glow), solid);\n"
    "}\n";
static const char fire_fragment[] =
    "varying vec3 normal, colour; varying float glow;\n"        // normal.xy: -1 to 1 across the flame, z: its kind
    "void main() {\n"
    "    float r = length(normal.xy);\n"
    "    if (normal.z < -0.5) {\n"                             // a ball of fire, which hides what is behind it
    "        float edge = r + (0.10 * sin(atan(normal.y, normal.x) * 5.0 + glow * 9.0) + 0.08 * sin(atan(normal.y, normal.x) * 8.0 - glow * 13.0)) * r, c = 1.0 - smoothstep(0.55, 0.95, edge);\n"
    "        gl_FragColor = vec4(mix(colour, vec3(1.0, 0.95, 0.7), (1.0 - smoothstep(0.0, 0.6, r)) * glow) * c, c) * min(glow * 1.6, 1.0);\n"
    "        return;\n"
    "    }\n"
    "    float a = normal.z < 0.5 ? pow(max(1.0 - r, 0.0), 1.6) : pow(max(1.0 - abs(normal.x), 0.0), 1.3) * (1.0 - normal.y) * 0.5;\n"
    "    gl_FragColor = vec4((colour + vec3(0.7, 0.6, 0.4) * a * a) * a * glow, 0.0);\n"
    "}\n";

static const char dial_fragment[] =             // speed around air and fuel, like the dashboard's dial
    "uniform vec4 values; uniform float time, soft; varying vec2 uv;\n"        // speed, air, fuel, way done
    "float ring(float r, float a, float b) { return smoothstep(a - soft, a + soft, r) * (1.0 - smoothstep(b - soft, b + soft, r)); }\n"
    "void main() {\n"
    "    vec2 p = uv * 1.04; float r = length(p), turn = atan(p.x, p.y) / 6.28318;\n"
    "    float plate = 1.0 - smoothstep(1.0 - soft, 1.0 + soft, r);\n"
    "    vec4 c = vec4(0.02, 0.03, 0.08, 0.55) * plate;\n"
    "    float t = turn / 0.8 + 0.5, notch = step(0.12, abs(fract(t * 34.0) - 0.5) * 2.0);\n"
    "    float gauge = ring(r, 0.72, 0.94) * step(0.0, t) * step(t, 1.0) * notch;\n"
    "    vec3 on = mix(vec3(0.25, 0.65, 1.0), vec3(1.0, 0.35, 0.6), t);\n"
    "    c = mix(c, vec4(floor(t * 34.0) < floor(values.x * 34.0 + 0.5) ? on : vec3(0.13, 0.16, 0.30), 1.0), gauge);\n"
    "    float up = step(0.0, p.y), half_turn = abs(p.y) < 0.07 ? 0.0 : 1.0, have = up > 0.5 ? values.y : values.z;\n"
    "    float along = up > 0.5 ? atan(-p.x, p.y) / 3.0 + 0.5 : atan(-p.x, -p.y) / 3.0 + 0.5;\n"
    "    along = 1.0 - along;\n"
    "    vec3 full = up > 0.5 ? vec3(0.35, 0.85, 1.0) : vec3(1.0, 0.70, 0.25);\n"
    "    if (have < 0.25) full = mix(full, vec3(1.0, 0.15, 0.1), 0.5 + 0.5 * sin(time * 9.0));\n"
    "    vec3 none = have <= 0.0 ? vec3(0.8, 0.05, 0.05) * (0.5 + 0.5 * sin(time * 9.0)) : vec3(0.13, 0.16, 0.30);\n"
    "    c = mix(c, vec4(along < have ? full : none, 1.0), ring(r, 0.46, 0.64) * half_turn * step(0.0, along) * step(along, 1.0));\n"
    "    if (c.a < 0.004) discard;\n"
    "    gl_FragColor = c;\n"
    "}\n";
static const char bar_fragment[] =
    "uniform vec4 values; varying vec2 uv;\n"
    "void main() {\n"
    "    float edge = abs(uv.y);\n"
    "    vec3 c = uv.x * 0.5 + 0.5 < values.w ? vec3(0.45, 0.95, 0.65) : vec3(0.15, 0.18, 0.32);\n"
    "    gl_FragColor = vec4(edge > 0.6 ? vec3(0.02, 0.03, 0.08) : c, edge > 0.6 ? 0.55 : 0.95);\n"
    "}\n";

typedef enum { P_SPACE, P_PICTURE, P_ROAD, P_SHIP, P_FIRE, P_DIAL, P_BAR, PROGRAMS } Program;
static GLuint programs[PROGRAMS], current;

static GLuint shader(GLenum type, const char *a, const char *b, const char *c) {
    const char *text[] = {"#version 120\n", a, b, c};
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
typedef struct { float at[4], normal[4], colour[4]; } ShipVertex;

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

// Built from cubes, a little larger than the original's pixels. Its shape is a
// few tubes and wings, given in those pixels: x and y from the middle and the
// ground (y not stretched), z forward from the point the game calls the ship's place.
typedef struct { float z, y, wide, up, down; } Section;
typedef struct { float at[3]; float colour[4]; } Cube;
enum { CUBES_X = 21, CUBES_Y = 14, CUBES_Z = 28, SHIP_ROOM = 16000, PIECES = 400 };
static const float CUBE = 1.4f, CUBE_HIGH = 1.4f / TALL, TAIL = -29;
static ShipVertex hull[SHIP_ROOM];
static Cube pieces[PIECES];                 // the outer cubes, thinned out, for when it bursts
static int hull_count, piece_count;

enum { NOTHING, BLUE, STEEL, DARK, GLASS, GLINT, HEAT, EMBER, RING, PIPE, MATERIALS };
static const float paint[MATERIALS][4] = {
    [BLUE] = {0.45f, 0.71f, 0.85f}, [STEEL] = {0.28f, 0.52f, 0.73f}, [DARK] = {0.11f, 0.24f, 0.52f}, [GLASS] = {0.04f, 0.05f, 0.50f}, [GLINT] = {0.95f, 0.97f, 1.0f},
    [HEAT] = {1.0f, 0.42f, 0.08f, 1}, [EMBER] = {0.86f, 0.12f, 0.03f, 1}, [RING] = {0.13f, 0.25f, 0.45f}, [PIPE] = {0.62f, 0.84f, 0.94f},
};
static u8 grid[CUBES_X + 2][CUBES_Y + 2][CUBES_Z + 2];     // with an empty border

static float noise(int n) { n = (n << 13) ^ n; return 1 - ((n * (n * n * 15731 + 789221) + 1376312589) & 0x7FFFFFFF) / 1073741824.f; }

// How far out a point is in a tube: below 1 is inside.
static float in_tube(const Section *s, int sections, float x, float y, float z) {
    for (int i = 1; i < sections; i++) {
        if (z < s[i - 1].z || z >= s[i].z) continue;
        float t = (z - s[i - 1].z) / (s[i].z - s[i - 1].z);
        #define AT(part) (s[i - 1].part + (s[i].part - s[i - 1].part) * t)
        float dy = y - AT(y), across = x / AT(wide), up = dy / (dy > 0 ? AT(up) : AT(down));
        #undef AT
        return across * across + up * up;
    }
    return 9;
}

static int material(float x, float y, float z) {
    static const Section body[] = {{-26, 5.2f, 5.4f, 4.4f, 3.8f}, {-20, 5.6f, 7.0f, 5.0f, 4.4f}, {-8, 5.4f, 6.4f, 4.8f, 3.8f}, {2, 4.4f, 4.4f, 3.2f, 2.8f}, {10, 3.6f, 1.6f, 1.4f, 1.4f}};
    static const Section nozzle[] = {{-29, 5.4f, 3.7f, 3.1f, 3.1f}, {-25, 5.4f, 3.7f, 3.1f, 3.1f}};
    static const Section cabin[] = {{-16, 9.4f, 2.6f, 2.4f, 2}, {-11, 9.8f, 3.6f, 3.6f, 3}, {-5, 8.8f, 3.4f, 3.2f, 3}, {1, 6.8f, 1.6f, 1.4f, 2}};
    static const Section pod[] = {{-28, 4.4f, 3.9f, 3.1f, 3.1f}, {-22, 4.4f, 4.3f, 3.4f, 3.3f}, {-12, 4.4f, 3.8f, 3.0f, 2.9f}, {-4, 4.2f, 1.6f, 1.3f, 1.3f}};
    x = SDL_fabsf(x);
    if (in_tube(cabin, 4, x, y, z) < 1) return y > 11.2f && z > -12.5f && z < -10.5f && x < 0.8f ? GLINT : GLASS;
    float r = in_tube(nozzle, 2, x, y, z);
    if (r < 1) return r < 0.35f && z < -27 ? NOTHING : r < 0.35f ? RING : PIPE;
    r = in_tube(pod, 4, x - 10.6f, y, z);
    if (r < 1) {
        if (z < -26.6f && r < 0.62f) return NOTHING;        // the engine sits a little inside
        if (z < -25 && r < 0.62f) return r < 0.2f ? HEAT : EMBER;
        if (z < -26.6f) return RING;
        return y < 3.2f ? DARK : z > -20 && z < -18 ? PIPE : STEEL;
    }
    if (in_tube(body, 5, x, y, z) < 1) return y < 3.8f ? DARK : x < 0.8f && z > -3 ? PIPE : y > 8 || z > 2 ? BLUE : STEEL;
    if (x > 4 && x < 11 && y > 4.4f && y < 6.7f && z > -24 && z < -1 - (x - 4) * 1.4f) return z > -3.5f - (x - 4) * 1.4f ? PIPE : BLUE;      // wings
    if (x > 4.6f && x < 6.2f && y > 8 && y < 12.6f && z > -24 && z < -14 - (y - 8) * 1.4f) return y > 11.4f ? PIPE : STEEL;                    // fins
    return NOTHING;
}

static void face(const float *middle, int axis, int side, const float *colour) {
    static const float corner[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}};
    static const float half[3] = {CUBE / 2, CUBE_HIGH / 2, CUBE / 2};
    if (hull_count + 6 > SHIP_ROOM) { SDL_Log("The ship has too many cubes"); return; }
    for (int i = 0; i < 6; i++) {
        ShipVertex *o = &hull[hull_count++];
        *o = (ShipVertex){.at = {middle[0], middle[1], middle[2], 1}};
        int a = (axis + 1) % 3, b = (axis + 2) % 3;
        o->at[axis] += side * half[axis];
        o->at[a] += corner[i][0] * half[a];
        o->at[b] += corner[i][1] * half[b];
        o->normal[axis] = side;
        memcpy(o->colour, colour, sizeof o->colour);
    }
}

static void build_ship(void) {
    #define PLACE(i, j, k) {((i) - (CUBES_X + 1) / 2) * CUBE, ((j) - 0.5f) * CUBE_HIGH, TAIL + ((k) - 0.5f) * CUBE}
    for (int i = 1; i <= CUBES_X; i++) for (int j = 1; j <= CUBES_Y; j++) for (int k = 1; k <= CUBES_Z; k++) {
        float p[3] = PLACE(i, j, k);
        grid[i][j][k] = material(p[0], p[1], p[2]);
    }
    int outer = 0;
    for (int i = 1; i <= CUBES_X; i++) for (int j = 1; j <= CUBES_Y; j++) for (int k = 1; k <= CUBES_Z; k++) {
        int m = grid[i][j][k], seen = 0;
        if (!m) continue;
        float middle[3] = PLACE(i, j, k), colour[4], shade = 1 + 0.07f * noise(SDL_abs(i - (CUBES_X + 1) / 2) * 31 + j * 57 + k * 131);
        for (int n = 0; n < 4; n++) colour[n] = paint[m][n] * (n < 3 ? shade : 1);
        for (int axis = 0; axis < 3; axis++) for (int side = -1; side <= 1; side += 2) {
            int at[3] = {i, j, k}, around = 0;
            at[axis] += side;
            if (grid[at[0]][at[1]][at[2]]) continue;
            for (int n = 1; n < 3; n++) for (int d = -1; d <= 1; d += 2) {      // corners get less light
                int beside[3] = {at[0], at[1], at[2]}, o = (axis + n) % 3;
                beside[o] += d;
                around += beside[0] >= 0 && beside[1] >= 0 && beside[2] >= 0 && beside[0] < CUBES_X + 2 && beside[1] < CUBES_Y + 2 && beside[2] < CUBES_Z + 2 && grid[beside[0]][beside[1]][beside[2]];
            }
            float lit[4] = {colour[0] * (1 - 0.13f * around), colour[1] * (1 - 0.13f * around), colour[2] * (1 - 0.13f * around), colour[3]};
            face(middle, axis, side, colour[3] ? colour : lit);
            seen = 1;
        }
        if (seen && outer++ % 4 == 0 && piece_count < PIECES) {
            Cube *c = &pieces[piece_count++];
            memcpy(c->at, middle, sizeof c->at);
            memcpy(c->colour, colour, sizeof c->colour);
        }
    }
    #undef PLACE
}

static const float POD_X = 10.6f, POD_Y = 4.4f, POD_Z = -27;

// ---- Drawing -----------------------------------------------------------------

typedef struct { float x, y, z, bank, nose, size; } Pose;

static void turn(const Pose *p, const float *in, float *out, int move) {
    float cb = SDL_cosf(p->bank), sb = SDL_sinf(p->bank), cn = SDL_cosf(p->nose), sn = SDL_sinf(p->nose);
    float pivot_y = move ? 5 : 0, pivot_z = move ? -14 : 0;
    float x = in[0], y = (in[1] - pivot_y) * (move ? TALL : 1), z = in[2] - pivot_z;
    float a = y * cn + z * sn, b = z * cn - y * sn;
    y = a * cb - x * sb;
    x = x * cb + a * sb;
    if (move) {
        out[0] = p->x + x * p->size;
        out[1] = p->y + (y / TALL + pivot_y) * p->size;
        out[2] = p->z + (b + pivot_z) * p->size / ROW;
    } else { out[0] = x; out[1] = y; out[2] = b; }
}

static void send(const void *data, int count, size_t size) {
    glBindBuffer_(GL_ARRAY_BUFFER, stream);
    glBufferData_(GL_ARRAY_BUFFER, count * size, data, GL_STREAM_DRAW);
}

static void ship_format(int on) {
    for (int i = 0; i < 3; i++) {
        glVertexAttribPointer_(i, 4, GL_FLOAT, GL_FALSE, sizeof(ShipVertex), (void *)(i * 4 * sizeof(float)));
        if (i) { if (on) glEnableVertexAttribArray_(i); else glDisableVertexAttribArray_(i); }
    }
}

static int whole_ship(const Pose *pose, ShipVertex *out) {
    for (int i = 0; i < hull_count; i++) {
        out[i] = hull[i];
        turn(pose, hull[i].at, out[i].at, 1);
        turn(pose, hull[i].normal, out[i].normal, 0);
    }
    return hull_count;
}

static int burst_ship(const Pose *pose, float burst, ShipVertex *out) {     // every cube flies its own way
    static const float corner[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}};
    int count = 0;
    float burnt = 1 / (1 + burst * 0.015f);
    for (int i = 0; i < piece_count; i++) {
        const Cube *c = &pieces[i];
        float middle[3];
        turn(pose, c->at, middle, 1);
        for (int k = 0; k < 3; k++) {
            float from = (c->at[k] - (k == 1 ? 5 : k == 2 ? -14 : 0)) * 0.16f;
            middle[k] += burst * (from + noise(i * 3 + k) * 1.4f + (k == 1 ? 1.3f - burst * 0.05f : 0)) / (k == 2 ? ROW : 1);
        }
        Pose spin = {.bank = pose->bank + noise(i) * burst * 0.35f, .nose = pose->nose + noise(i + 999) * burst * 0.35f};
        for (int f = 0; f < 6; f++) for (int j = 0; j < 6; j++) {
            float p[3], n[3] = {0}, q[3];
            int axis = f / 2, side = f & 1 ? 1 : -1;
            p[axis] = side; p[(axis + 1) % 3] = corner[j][0]; p[(axis + 2) % 3] = corner[j][1];
            n[axis] = side;
            turn(&spin, p, q, 0);
            ShipVertex *o = &out[count++];
            *o = (ShipVertex){.at = {middle[0] + q[0] * CUBE * 0.95f, middle[1] + q[1] * CUBE_HIGH * 0.95f, middle[2] + q[2] * CUBE * 0.95f / ROW, 1}};
            turn(&spin, n, o->normal, 0);
            for (int k = 0; k < 4; k++) o->colour[k] = c->colour[k] * (k < 3 ? burnt : 1);
        }
    }
    return count;
}

static void draw_ship(const Pose *pose, float burst, int hidden) {
    static ShipVertex out[SHIP_ROOM];
    int count = burst > 0 ? burst_ship(pose, burst, out) : whole_ship(pose, out);
    send(out, count, sizeof *out);
    ship_format(1);
    use(P_SHIP);
    if (hidden) {                               // a tunnel in front of it: let it shine through
        glUniform1f_(at("solid"), 0.3f);
        glEnable_(GL_BLEND);
        glBlendFunc_(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask_(GL_FALSE);
        glDepthFunc_(GL_GREATER);
        glDrawArrays_(GL_TRIANGLES, 0, count);
        glDepthFunc_(GL_LESS);
        glDepthMask_(GL_TRUE);
        glDisable_(GL_BLEND);
    }
    glUniform1f_(at("solid"), 1);
    glDrawArrays_(GL_TRIANGLES, 0, count);
    ship_format(0);
}

static ShipVertex fire[600];
static int fire_count;

static void spark(float x, float y, float z, float w, float h, const float *colour, float strength, int ball) {
    static const float corner[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}};
    if (fire_count + 6 > 600) return;
    for (int i = 0; i < 6; i++) fire[fire_count++] = (ShipVertex){{x + corner[i][0] * w, y + corner[i][1] * h / TALL, z, 1},
        {corner[i][0], corner[i][1], ball ? -1 : 0, 0}, {colour[0], colour[1], colour[2], strength}};
}

static void tongue(const Pose *p, float x, float length, float strength) {      // a flame behind an engine
    static const float across[2][2] = {{2.7f, 0}, {0, 2.3f}};
    for (int i = 0; i < 2; i++) {
        float a[3] = {x - across[i][0], POD_Y - across[i][1], POD_Z}, b[3] = {x + across[i][0], POD_Y + across[i][1], POD_Z};
        float c[3] = {x + across[i][0] * 0.3f, POD_Y + across[i][1] * 0.3f, POD_Z - length}, d[3] = {x - across[i][0] * 0.3f, POD_Y - across[i][1] * 0.3f, POD_Z - length};
        const float *q[6] = {a, b, c, c, d, a};
        static const float uv[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}};
        for (int k = 0; k < 6 && fire_count < 600; k++) {
            ShipVertex *v = &fire[fire_count++];
            *v = (ShipVertex){{0, 0, 0, 1}, {uv[k][0], uv[k][1], 1, 0}, {1, 0.32f, 0.06f, strength}};
            turn(p, q[k], v->at, 1);
        }
    }
}

static void draw_fire(void) {
    if (!fire_count) return;
    send(fire, fire_count, sizeof *fire);
    ship_format(1);
    use(P_FIRE);
    glEnable_(GL_BLEND);
    glBlendFunc_(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask_(GL_FALSE);
    glDrawArrays_(GL_TRIANGLES, 0, fire_count);
    glDepthMask_(GL_TRUE);
    glDisable_(GL_BLEND);
    ship_format(0);
    fire_count = 0;
}

static GLuint scene_texture, dash_texture, font_texture;

static void upload(GLuint t, int w, int h, const void *rgba, int smooth) {
    glBindTexture_(GL_TEXTURE_2D, t);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D_(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, rgba);
}

static void screen_quads(const float (*v)[4], int count) {
    send(v, count, sizeof *v);
    glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glDrawArrays_(GL_TRIANGLES, 0, count);
}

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

static void words(const char *text, float x, float y, float size, float r, float g, float b) {
    float v[32 * 6][4];
    int n = 0;
    for (; *text && n < 32 * 6; text++, x += size) {
        int c = *text & 127;
        n = add_quad(v, n, x, y, size, size, (c % 16) / 16.f, (c / 16) / 8.f, (c % 16 + 1) / 16.f, (c / 16 + 1) / 8.f);
    }
    use(P_PICTURE);
    glBindTexture_(GL_TEXTURE_2D, font_texture);
    glUniform2f_(at("picture_size"), 128, 64);
    glUniform2f_(at("pixel"), size / 8 * height / SCREEN_HIGH, size / 8 * height / SCREEN_HIGH);
    glUniform4f_(at("tint"), r, g, b, 1);
    screen_quads(v, n);
}

static void draw_dashboard(int whole) {
    static u32 px[SCREEN_W * SCREEN_H];
    float v[18][4];
    int n = 0;
    host_dashboard(px);
    if (!whole) memset(px + SEEN_THROUGH * SCREEN_W, 0, (SCREEN_H - SEEN_THROUGH) * SCREEN_W * sizeof *px);    // only messages
    upload(dash_texture, SCREEN_W, SCREEN_H, px, 1);
    glUniform1f_(at("classic"), 0);
    use(P_PICTURE);
    glUniform2f_(at("picture_size"), SCREEN_W, SCREEN_H);
    glUniform2f_(at("pixel"), height / SCREEN_HIGH, height * TALL / SCREEN_HIGH);
    glUniform4f_(at("tint"), 1, 1, 1, 1);
    float bottom = whole ? 1 : SEEN_THROUGH / (float)SCREEN_H, more = wide_half - 160;
    if (whole && more > 0) {        // stretch the plain ends of the dashboard over a wide screen
        const float end = 14 / 320.f;
        n = add_quad(v, n, -160 - more, 0, more + 14, SCREEN_HIGH, 0, 0, end, 1);
        n = add_quad(v, n, -146, 0, 292, SCREEN_HIGH, end, 0, 1 - end, 1);
        n = add_quad(v, n, 146, 0, more + 14, SCREEN_HIGH, 1 - end, 0, 1, 1);
    } else n = add_quad(v, n, -160, 0, 320, SCREEN_HIGH * bottom, 0, 0, 1, bottom);
    screen_quads(v, n);
}

static void draw_instruments(const Step *s, float time) {
    float v[6][4], size = 33, x = -wide_half + size + 9, y = SCREEN_HIGH - size - 9, done = (float)(s->z - 3) / SDL_max(road.length - 3, 1);
    char text[24];
    for (int p = P_DIAL; p <= P_BAR; p++) {
        use(p);
        glUniform4f_(at("values"), s->speed, s->air, s->fuel, done);
        glUniform1f_(at("time"), time);
        glUniform1f_(at("soft"), SCREEN_HIGH / height / size);
        if (p == P_DIAL) add_quad(v, 0, x - size, y - size, size * 2, size * 2, -1, 1, 1, -1);
        else add_quad(v, 0, -70, 8, 140, 4, -1, -1, 1, 1);
        screen_quads((const float (*)[4])v, 6);
    }
    words("O2", x - 5.5f, y - 9, 5.5f, 0.55f, 0.9f, 1);
    words("FUEL", x - 11, y + 4, 5.5f, 1, 0.78f, 0.4f);
    SDL_snprintf(text, sizeof text, "GRAVITY %d", road.gravity);
    words(text, x + size + 6, SCREEN_HIGH - 16, 5.5f, 0.75f, 0.8f, 0.9f);
    if (s->jump_help) words("JUMP-O MASTER", x + size + 6, SCREEN_HIGH - 25, 5.5f, 0.5f, 1, 0.6f);
}

static void look(float *m, float ex, float ey, float ez, float pitch, float roll, float high, float aspect) {
    // Projection * roll * pitch * move, column by column. Only what is needed: the camera looks along the road.
    float f = 1 / SDL_tanf(high * SDL_PI_F / 360), n = 2, r = ROW * (ROAD_AHEAD + 8), c = SDL_cosf(pitch), s = SDL_sinf(pitch), cr = SDL_cosf(roll), sr = SDL_sinf(roll);
    float view[3][4] = {{1, 0, 0, -ex}, {0, c, s, -ey * c - ez * s}, {0, -s, c, ey * s - ez * c}}, t[4][4];
    for (int k = 0; k < 4; k++) {
        float x = view[0][k] * cr - view[1][k] * sr, y = view[0][k] * sr + view[1][k] * cr, z = view[2][k], w = k == 3;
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

static void draw_scene(int view, const Step *a, const Step *b, float light) {
    static double last_time;
    static float bank, nose, lift;
    double now = plat_time(), passed = SDL_clamp(now - last_time, 0, 0.1);
    float t = SDL_clamp((float)((now - b->time) * 36), 0, 1), aspect = width / (float)height, clock = SDL_fmod(now, 1000);
    last_time = now;
    Step s = *b;
    s.z = a->z + (b->z - a->z) * t;
    s.x = mix(a->x, b->x, t);
    s.y = mix(a->y, b->y, t);
    s.speed = mix(a->speed, b->speed, t);
    int classic = view == VIEW_CLASSIC, cockpit = view == VIEW_COCKPIT;
    float burst = b->burst ? b->burst - 1 + t : 0, away = b->finished ? b->finished - 1 + t : 0;
    int engines = !s.burst && s.state != SHIP_NO_FUEL && s.state != SHIP_NO_AIR;

    float follow = 1 - SDL_expf(-(float)passed * 12);
    bank += (SDL_clamp((b->x - a->x) * 0.11f, -0.45f, 0.45f) - bank) * follow;
    nose += (SDL_clamp((b->y - a->y) * 0.05f, -0.3f, 0.3f) - nose) * follow;
    float above = SDL_max(s.y, -30);
    lift += (above - lift) * (1 - SDL_expf(-(float)passed * 7));

    float camera[16], map[4], ship_z = away * away * 0.004f;     // after the end it leaves the camera behind
    float shake = burst > 0 && burst < 14 ? (14 - burst) * 0.16f : 0;
    float sx = shake * noise((int)(clock * 60)), sy = shake * noise((int)(clock * 60) + 7);
    if (cockpit) look(camera, s.x + sx, (s.y + 13) * TALL + sy, 6, -0.17f, -bank * 0.35f, 62, aspect);
    else look(camera, s.x * 0.82f + sx, 92 + lift * 0.45f + sy, 158, -0.36f, -bank * 0.12f, 56, aspect);
    // The picture covers the screen; the original's 4:3 part stays where it was in the classic view.
    float across = wide_half / 160, picture = SEEN_THROUGH * TALL;
    float zoom = classic || cockpit ? SDL_max(across, 1) : SDL_max(across * 1.05f, SCREEN_HIGH / picture * 1.02f);
    map[0] = across / zoom;
    map[1] = -SCREEN_HIGH / picture / zoom;
    map[2] = 0.5f - map[0] / 2 + (classic ? 0 : SDL_clamp(s.x / 161 * (1 - map[0]) * 0.4f, -(1 - map[0]) / 2, (1 - map[0]) / 2));
    map[3] = -map[1];
    if (classic || cockpit) map[3] = -map[1] + (1 - 1 / zoom) * 0.35f;

    glViewport_(0, 0, width, height);
    glDisable_(GL_BLEND);
    glDisable_(GL_DEPTH_TEST);
    glClear_(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnableVertexAttribArray_(0);
    glActiveTexture_(GL_TEXTURE0);
    glBindTexture_(GL_TEXTURE_2D, scene_texture);
    static const float all[6][4] = {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}};
    set_common(P_SPACE, classic, camera, map);
    screen_quads(all, 6);

    glEnable_(GL_DEPTH_TEST);
    set_common(P_ROAD, classic, camera, map);
    float colours[72][3];
    for (int i = 0; i < 72; i++) for (int k = 0; k < 3; k++) colours[i][k] = road.colours[i][k] / 255.f;
    glUniform3fv_(at("colours"), 72, colours[0]);
    glUniform1f_(at("ship_z"), (float)s.z);
    if (s.burst || s.y < -8) glUniform3f_(at("ship"), 0, -1e4f, 0);
    else glUniform3f_(at("ship"), s.x, s.y, ship_z + (classic ? 0.15f : -0.17f));
    glUniform2f_(at("fog"), classic ? 6.6f : ROAD_AHEAD * 0.55f, classic ? 7.9f : ROAD_AHEAD - 1);
    glUniform1f_(at("time"), clock);
    glUniform1f_(at("flame"), classic ? 0 : s.burst ? SDL_max(0, 3 - burst * 0.2f) : engines ? 0.35f + 0.5f * s.speed : 0);
    int from = SDL_clamp((int)s.z - 2, 0, ROAD_ROWS), to = SDL_clamp((int)s.z + (classic ? 8 : ROAD_AHEAD), from, ROAD_ROWS);
    glBindBuffer_(GL_ARRAY_BUFFER, road_buffer);
    glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glDrawArrays_(GL_TRIANGLES, first_vertex[from], first_vertex[to] - first_vertex[from]);

    set_common(P_SHIP, classic, camera, map);
    set_common(P_FIRE, classic, camera, map);
    Pose pose = {s.x, s.y, ship_z + (classic ? -POD_Z / ROW : 0), bank, nose, 1};    // the original drew its tail at that place
    if (!cockpit || away > 6) {
        if (burst < 42) draw_ship(&pose, burst, view == VIEW_CHASE && !s.burst && s.y > -1);
        if (engines) for (int side = -1; side <= 1; side += 2) {
            float flicker = 0.85f + 0.15f * SDL_sinf(clock * 70 + side), long_ = (5 + 17 * s.speed + away) * flicker;
            tongue(&pose, side * POD_X, long_, classic ? 0.6f : 0.95f);
            float hot[3] = {0.9f, 0.2f, 0.03f};
            float p[3] = {side * POD_X, POD_Y, POD_Z - 1}, q[3];
            turn(&pose, p, q, 1);
            spark(q[0], q[1], q[2], 6.5f, 5.5f, hot, 0.4f * flicker, 0);
        }
    }
    draw_fire();
    if (burst > 0 && burst < 42) {
        float heat = SDL_max(0, 1 - burst / 30), halo[3] = {0.9f, 0.35f, 0.08f};
        spark(s.x, s.y + 8, -0.2f, 70, 60, halo, heat * 0.8f, 0);
        for (int i = 0; i < 16; i++) {
            float age = burst - i * 1.2f, life = 16 + 5 * noise(i * 7);
            if (age < 0 || age > life) continue;
            float grow = 1 - SDL_expf(-age * 0.35f), left = 1 - age / life, size = (i ? 10 + 5 * noise(i * 9) : 22) * (0.35f + grow);
            float colour[3] = {0.55f + 0.45f * left, 0.08f + 0.45f * left, 0.02f + 0.08f * left};
            spark(s.x + noise(i * 5) * 20 * grow, s.y + 8 + noise(i * 5 + 1) * 12 * grow + age * 0.5f, -0.2f, size, size, colour, left, 1);
        }
        glDisable_(GL_DEPTH_TEST);              // it bursts out in front of the block that was hit
        draw_fire();
        glEnable_(GL_DEPTH_TEST);
    }

    glDisable_(GL_DEPTH_TEST);
    glEnable_(GL_BLEND);
    glBlendFunc_(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (view == VIEW_CHASE) draw_instruments(&s, clock);
    if (light < 1) {                // the game fades by changing its colours
        use(P_PICTURE);
        glBindTexture_(GL_TEXTURE_2D, font_texture);
        glUniform2f_(at("picture_size"), 128, 64);
        glUniform2f_(at("pixel"), 1, 1);
        glUniform4f_(at("tint"), 0, 0, 0, 1 - light);
        float v[6][4];
        for (int i = 0; i < 6; i++) { v[i][0] = all[i][0]; v[i][1] = all[i][1]; v[i][2] = 0.5f / 128 + 1e-4f * all[i][0]; v[i][3] = 0.5f / 64; }
        screen_quads((const float (*)[4])v, 6);
    }
    draw_dashboard(view != VIEW_CHASE);        // its colours have faded already
    glDisable_(GL_BLEND);
    glDisableVertexAttribArray_(0);
}

// ---- Set-up -------------------------------------------------------------------

static int make_target(int w, int h) {
    if (shown_texture && width == w && height == h) return 1;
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
    shown_id = (GLuint)SDL_GetNumberProperty(SDL_GetTextureProperties(shown_texture), SDL_PROP_TEXTURE_OPENGL_TEXTURE_NUMBER, 0);
    width = w;
    height = h;
    SDL_FlushRenderer(renderer);
    if (!shown_id || !SDL_GL_MakeCurrent(window, context)) return 0;
    if (!target) {
        glGenFramebuffers_(1, &target);
        glGenFramebuffers_(1, &multi_target);
        glGenRenderbuffers_(1, &multi_colour);
        glGenRenderbuffers_(1, &multi_depth);
    }
    GLint most = 0;
    glGetIntegerv_(GL_MAX_SAMPLES, &most);
    int samples = SDL_min(most, SAMPLES);
    glBindRenderbuffer_(GL_RENDERBUFFER, multi_colour);
    glRenderbufferStorageMultisample_(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
    glBindRenderbuffer_(GL_RENDERBUFFER, multi_depth);
    glRenderbufferStorageMultisample_(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
    glBindFramebuffer_(GL_FRAMEBUFFER, multi_target);
    glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, multi_colour);
    glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, multi_depth);
    int ok = glCheckFramebufferStatus_(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer_(GL_FRAMEBUFFER, target);
    glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shown_id, 0);
    return ok && glCheckFramebufferStatus_(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static int set_up(void) {
#define X(type, name) if (!(gl##name##_ = (type)SDL_GL_GetProcAddress("gl" #name))) { SDL_Log("No 3D: gl" #name " is missing"); return 0; }
    GL_FUNCTIONS(X)
#undef X
    int ok = build(P_SPACE, screen_vertex, scene_code, space_fragment) & build(P_PICTURE, screen_vertex, "", picture_fragment)
           & build(P_ROAD, road_vertex, scene_code, road_fragment) & build(P_SHIP, ship_vertex, "", ship_fragment)
           & build(P_FIRE, ship_vertex, "", fire_fragment) & build(P_DIAL, screen_vertex, "", dial_fragment) & build(P_BAR, screen_vertex, "", bar_fragment);
    if (!ok) return 0;
    glGenBuffers_(1, &road_buffer);
    glGenBuffers_(1, &stream);
    glGenTextures_(1, &scene_texture);
    glGenTextures_(1, &dash_texture);
    glGenTextures_(1, &font_texture);
    static u32 font[64][128];
    for (int c = 0; c < 128; c++) for (int i = 0; i < 64; i++)
        if (font8x8_basic[c][i / 8] >> (i % 8) & 1) font[c / 16 * 8 + i / 8][c % 16 * 8 + i % 8] = 0xFFFFFFFF;
    font[0][0] = font[0][1] = font[1][0] = font[1][1] = 0xFFFFFFFF;     // letter 0: a plain area
    upload(font_texture, 128, 64, font, 1);
    build_ship();
    return 1;
}

int view3d_init(SDL_Window *w, SDL_Renderer *r) {
    window = w;
    renderer = r;
    if (SDL_strcmp(SDL_GetRendererName(r), "opengl")) return 0;
    SDL_GLContext theirs = SDL_GL_GetCurrentContext();
    if (!theirs) return 0;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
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

SDL_Texture *view3d_draw(int view, int w, int h) {
    static int have;
    Step a, b;
    float light;
    int id = context ? host_road_steps(&a, &b, &light) : 0;
    if (!id || w < 16 || h < 16) return NULL;
    SDL_GLContext theirs = SDL_GL_GetCurrentContext();
    int ok = make_target(w, h);
    if (ok) {
        SDL_FlushRenderer(renderer);
        SDL_GL_MakeCurrent(window, context);
        if (id != have) {
            static u32 scene[SEEN_THROUGH][SCREEN_W];
            host_road_info(&road);
            have = id;
            build_road();
            for (int y = 0; y < SEEN_THROUGH; y++) for (int x = 0; x < SCREEN_W; x++) {
                const u8 *c = road.colours[road.scene[y][x]];
                scene[y][x] = 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2];
            }
            upload(scene_texture, SCREEN_W, SEEN_THROUGH, scene, 1);
        }
        wide_half = SCREEN_HIGH / 2 * w / h;
        glBindFramebuffer_(GL_FRAMEBUFFER, multi_target);
        draw_scene(view, &a, &b, light);
        glBindFramebuffer_(GL_READ_FRAMEBUFFER, multi_target);
        glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, target);
        glBlitFramebuffer_(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);     // resolve the samples
        glFlush_();
    }
    SDL_GL_MakeCurrent(window, theirs);
    return ok ? shown_texture : NULL;
}
