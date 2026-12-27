// Plays the original's music from the player's files, for the launcher. In the
// game the original program does so itself.
#pragma once
#include "host.h"

enum { INTRO_SONG, MENU_SONG, FIRST_ROAD_SONG, SONGS = FIRST_ROAD_SONG + ROAD_SONGS };
int music_play(int song);           // from the files at hand; -1 for silence. Returns 0 if that song isn't there
void music_run(double until);       // the notes up to a time on plat_time()'s clock; call it often
double music_length(int song);      // until it begins to repeat, in seconds; 0 if it isn't there
