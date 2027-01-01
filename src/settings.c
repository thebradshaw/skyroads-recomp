// The player's settings, kept as "name=value" lines in settings.ini in the save folder.
#include "settings.h"
#include <string.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

// SDL scancodes, and gamepad buttons: south or right trigger, start, east, back.
#define KEYS {{80}, {79}, {82}, {81}, {44}, {40, 88}, {41}, {19}}
#define BUTTONS {{13, -1}, {14, -1}, {11, -1}, {12, -1}, {0, 101}, {6, -1}, {1, -1}, {4, -1}}
Settings cfg = {.wide = 1, .view = VIEW_CLASSIC, .pixels = PIXELS_FINE, .ship = SHIP_ORIGINAL, .hud = HUD_FULL, .songs = 0xFFF, .touch_size = 1, .music = 100, .effects = 100, .key = KEYS, .pad = BUTTONS};

static const struct { const char *name; size_t at; } numbers[] = {
    {"crt", offsetof(Settings, crt)}, {"fullscreen", offsetof(Settings, fullscreen)},
    {"view", offsetof(Settings, view)}, {"wide", offsetof(Settings, wide)}, {"pixels", offsetof(Settings, pixels)},
    {"ship", offsetof(Settings, ship)}, {"hud", offsetof(Settings, hud)}, {"fps", offsetof(Settings, fps)},
    {"music", offsetof(Settings, music)}, {"effects", offsetof(Settings, effects)}, {"songs", offsetof(Settings, songs)}, {"last", offsetof(Settings, last)},
    {"touch", offsetof(Settings, touch)}, {"touch_size", offsetof(Settings, touch_size)},
};
#define NUMBERS (int)(sizeof numbers / sizeof *numbers)
static const char *const actions[A_COUNT] = {"left", "right", "up", "down", "jump", "start", "back", "pause"};
static const char *const games[2] = {"game", "xmas"};
static char path[1100];

void settings_reset_controls(void) {
    static const Settings fresh = {.key = KEYS, .pad = BUTTONS};
    memcpy(cfg.key, fresh.key, sizeof cfg.key);
    memcpy(cfg.pad, fresh.pad, sizeof cfg.pad);
}

int settings_set(const char *line) {
    for (int i = 0; i < 2; i++) if (!strncmp(line, games[i], 4) && line[4] == '=') {
        snprintf(cfg.game[i], sizeof cfg.game[i], "%s", line + 5);
        cfg.game[i][strcspn(cfg.game[i], "\r\n")] = 0;
        return 1;
    }
    char name[32], value[64];
    if (sscanf(line, " %31[a-z_] = %63[-0-9 ,]", name, value) != 2) return 0;
    char *end;
    int a = strtol(value, &end, 10);
    int b = strtol(end + strspn(end, " ,"), NULL, 10), two = strchr(value, ',') != NULL;
    for (int i = 0; i < NUMBERS; i++)
        if (!strcmp(name, numbers[i].name)) { *(int *)((char *)&cfg + numbers[i].at) = a; return 1; }
    for (int i = 0; i < A_COUNT; i++) {
        if (strncmp(name, "key_", 4) == 0 && !strcmp(name + 4, actions[i])) {
            cfg.key[i][0] = a;
            cfg.key[i][1] = two ? b : 0;
            return 1;
        }
        if (strncmp(name, "button_", 7) == 0 && !strcmp(name + 7, actions[i])) {
            cfg.pad[i][0] = a;
            cfg.pad[i][1] = two ? b : -1;
            return 1;
        }
    }
    return 0;
}

void settings_load(const char *dir) {
    snprintf(path, sizeof path, "%s/settings.ini", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1200];
    while (fgets(line, sizeof line, f)) settings_set(line);
    fclose(f);
}

void settings_save(void) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < 2; i++) if (cfg.game[i][0]) fprintf(f, "%s=%s\n", games[i], cfg.game[i]);
    for (int i = 0; i < NUMBERS; i++) fprintf(f, "%s=%d\n", numbers[i].name, *(int *)((char *)&cfg + numbers[i].at));
    for (int i = 0; i < A_COUNT; i++) fprintf(f, "key_%s=%d,%d\n", actions[i], cfg.key[i][0], cfg.key[i][1]);
    for (int i = 0; i < A_COUNT; i++) fprintf(f, "button_%s=%d,%d\n", actions[i], cfg.pad[i][0], cfg.pad[i][1]);
    fclose(f);
}
