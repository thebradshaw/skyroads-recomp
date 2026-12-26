// Translates the original program, on the player's computer, from the player's
// own copy of SKYROADS.EXE. See docs/ARCHITECTURE.md.
#pragma once
#include "x86.h"

typedef struct { int off; const char *code; } Patch;
extern const Patch patches[];               // patches.c
extern const int patch_count;
extern const u16 extra_entries[];
extern const int extra_entry_count;
extern const u16 changed_constants[];
extern const int changed_constant_count;

typedef struct { u8 data[0x18000]; u32 size; u16 ip, ss, sp; } GameImage;
extern GameImage game_image;                // the program as DOS would load it at LOAD_SEG

// recomp.c: turns SKYROADS.EXE into C. Returns the text (free it), or NULL.
char *recomp_translate(const u8 *exe, u32 size, char *error, int error_size);

// compile.c: translates the player's program and compiles it in memory. Returns
// 1 if the game can run, or 0 and a sentence for the player.
int recomp_build(char *error, int error_size);
