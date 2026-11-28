#ifndef TONESTACK_H
#define TONESTACK_H

#include "biquad.h"

typedef struct {
    float bass;     // 0.0 to 10.0
    float mid;      // 0.0 to 10.0
    float treble;   // 0.0 to 10.0
    float presence; // 0.0 to 10.0
    float sample_rate;

    Biquad bass_shelf;
    Biquad mid_peak;
    Biquad treble_shelf;
    Biquad presence_peak;
} ToneStack;

void tonestack_init(ToneStack *ts, float sample_rate);
void tonestack_set(ToneStack *ts, float bass, float mid, float treble, float presence);
float tonestack_process(ToneStack *ts, float in);

#endif // TONESTACK_H
