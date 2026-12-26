// Reads the player's own copies of the game's files, from a folder or a ZIP.
#include "host.h"
#include <ctype.h>
#include <stdlib.h>
#ifndef _WIN32
#include <dirent.h>
#endif

int find_file(const char *dir, const char *name, char *out, size_t n) {
    snprintf(out, n, "%s/%s", dir, name);
    FILE *f = fopen(out, "rb");
    if (f) { fclose(f); return 1; }
#ifndef _WIN32                          // DOS file names ignore case
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    int ok = 0;
    while (!ok && (e = readdir(d))) {
        const char *a = e->d_name, *b = name;
        while (*a && toupper((u8)*a) == toupper((u8)*b)) a++, b++;
        if (!*a && !*b) { snprintf(out, n, "%s/%s", dir, e->d_name); ok = 1; }
    }
    closedir(d);
    return ok;
#else
    return 0;
#endif
}

static u32 hash(const GameFile *f) {      // FNV-1a
    u32 h = 2166136261u;
    for (u32 i = 0; i < f->size; i++) h = (h ^ f->data[i]) * 16777619u;
    return h;
}

static struct { char name[16]; GameFile file; } cache[40];
static int cached, xmas;
static char dir[1024];
static GameFile zip;                        // instead of a folder

static int read_whole(const char *path, GameFile *g) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    *g = (GameFile){n > 0 && n < 256l << 20 ? malloc(n) : NULL, (u32)n};
    int ok = g->data && fread(g->data, 1, n, f) == (size_t)n;
    fclose(f);
    if (!ok) { free(g->data); g->data = NULL; }
    return ok;
}

const GameFile *data_open(const char *name) {
    char path[1100];
    GameFile g = {0};
    for (int i = 0; i < cached; i++)
        if (!strcmp(cache[i].name, name)) return &cache[i].file;
    if (cached == sizeof cache / sizeof *cache || strlen(name) > 15) return NULL;
    if (zip.data) g.data = zip_read(zip.data, zip.size, name, &g.size);
    else if (find_file(dir, name, path, sizeof path)) read_whole(path, &g);
    if (!g.data) return NULL;
    strcpy(cache[cached].name, name);
    cache[cached].file = g;
    return &cache[cached++].file;
}

// The program that the addresses in patches.c belong to: the freeware SkyRoads
// and the Xmas Special come with the same one, under two names.
static int known_program(const GameFile *f) { return f && f->size == 30472 && hash(f) == 0x2848AFE7; }

const GameFile *data_program(void) {
    const GameFile *f = data_open("SKYROADS.EXE");
    xmas = 0;
    if (known_program(f)) return f;
    f = data_open("SKYXMAS.EXE");
    if (!known_program(f)) return NULL;
    xmas = 1;
    return f;
}
int data_is_xmas(void) { return xmas; }

int data_set_source(const char *path) {
    while (cached) free(cache[--cached].file.data);
    free(zip.data);
    zip.data = NULL;
    snprintf(dir, sizeof dir, "%s", path);
    if (read_whole(path, &zip) && (zip.size < 4 || memcmp(zip.data, "PK", 2))) { free(zip.data); zip.data = NULL; }
    return data_program() && data_open("ROADS.LZS") && data_open("TREKDAT.LZS");
}
