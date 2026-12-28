#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

typedef struct decoder decoder;
// File ownership remains with the caller. Read returns stereo frames, zero at EOF,
// negative on decoder failure. The ES8311 is mono, both I2S slots get the same mix.
decoder *decode_open(FILE *file, bool mp3);
unsigned decode_rate(const decoder *d);
unsigned decode_duration(const decoder *d, bool *estimate);
// 0 = continue on the next worker turn, 1 = positioned, negative = failure.
int decode_seek(decoder *d,unsigned permille,uint64_t *frame);
unsigned decode_position(const decoder *d);
int decode_read(decoder *d, int16_t *stereo, unsigned frames);
void decode_close(decoder *d);
