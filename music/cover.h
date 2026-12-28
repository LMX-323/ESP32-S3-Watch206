#pragma once
#include "music.h"
#include <stdio.h>
typedef struct {
    unsigned generation,serial;
    char title[128],artist[128];
    uint16_t *pixels; // 410x502 RGB565
} music_cover;
music_cover *cover_read(const char *track,FILE *(*open_file)(const char *),bool (*cancelled)(void));
void cover_free(music_cover *image);
music_cover *music_take_cover(music_info token);
