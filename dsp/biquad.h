#ifndef BIQUAD_H
#define BIQUAD_H

#include "dsp_types.h"

typedef enum {
    BIQUAD_LOWPASS,
    BIQUAD_HIGHPASS,
    BIQUAD_BANDPASS,
    BIQUAD_NOTCH,
    BIQUAD_PEAK,
    BIQUAD_LOWSHELF,
    BIQUAD_HIGHSHELF
} BiquadFilterType;

typedef struct {
    float b0, b1, b2;
    float a1, a2;
    float z1, z2; // Direct Form II Transposed states
} Biquad;

void biquad_reset(Biquad *b);
void biquad_configure(Biquad *b, BiquadFilterType type, float freq, float sample_rate, float q, float gain_db);
float biquad_process(Biquad *b, float in);

#endif // BIQUAD_H
