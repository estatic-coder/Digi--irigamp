#include "biquad.h"
#include <math.h>

void biquad_reset(Biquad *b) {
    b->z1 = 0.0f;
    b->z2 = 0.0f;
}

void biquad_configure(Biquad *b, BiquadFilterType type, float freq, float sample_rate, float q, float gain_db) {
    if (freq <= 10.0f) freq = 10.0f;
    if (freq >= sample_rate * 0.49f) freq = sample_rate * 0.49f;
    if (q <= 0.01f) q = 0.01f;

    float omega = 2.0f * (float)M_PI * freq / sample_rate;
    float sn = sinf(omega);
    float cs = cosf(omega);
    float alpha = sn / (2.0f * q);
    float A = powf(10.0f, gain_db / 40.0f); // for peaking and shelving
    float beta = sqrtf(A + A);

    float a0 = 1.0f;

    switch (type) {
        case BIQUAD_LOWPASS:
            b->b0 = (1.0f - cs) * 0.5f;
            b->b1 = 1.0f - cs;
            b->b2 = (1.0f - cs) * 0.5f;
            a0    = 1.0f + alpha;
            b->a1 = -2.0f * cs;
            b->a2 = 1.0f - alpha;
            break;

        case BIQUAD_HIGHPASS:
            b->b0 = (1.0f + cs) * 0.5f;
            b->b1 = -(1.0f + cs);
            b->b2 = (1.0f + cs) * 0.5f;
            a0    = 1.0f + alpha;
            b->a1 = -2.0f * cs;
            b->a2 = 1.0f - alpha;
            break;

        case BIQUAD_BANDPASS:
            b->b0 = alpha;
            b->b1 = 0.0f;
            b->b2 = -alpha;
            a0    = 1.0f + alpha;
            b->a1 = -2.0f * cs;
            b->a2 = 1.0f - alpha;
            break;

        case BIQUAD_NOTCH:
            b->b0 = 1.0f;
            b->b1 = -2.0f * cs;
            b->b2 = 1.0f;
            a0    = 1.0f + alpha;
            b->a1 = -2.0f * cs;
            b->a2 = 1.0f - alpha;
            break;

        case BIQUAD_PEAK:
            b->b0 = 1.0f + alpha * A;
            b->b1 = -2.0f * cs;
            b->b2 = 1.0f - alpha * A;
            a0    = 1.0f + alpha / A;
            b->a1 = -2.0f * cs;
            b->a2 = 1.0f - alpha / A;
            break;

        case BIQUAD_LOWSHELF:
            b->b0 =    A * ((A + 1.0f) - (A - 1.0f) * cs + beta * sn);
            b->b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cs);
            b->b2 =    A * ((A + 1.0f) - (A - 1.0f) * cs - beta * sn);
            a0    =        (A + 1.0f) + (A - 1.0f) * cs + beta * sn;
            b->a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cs);
            b->a2 =        (A + 1.0f) + (A - 1.0f) * cs - beta * sn;
            break;

        case BIQUAD_HIGHSHELF:
            b->b0 =    A * ((A + 1.0f) + (A - 1.0f) * cs + beta * sn);
            b->b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cs);
            b->b2 =    A * ((A + 1.0f) + (A - 1.0f) * cs - beta * sn);
            a0    =        (A + 1.0f) - (A - 1.0f) * cs + beta * sn;
            b->a1 =  2.0f * ((A - 1.0f) - (A + 1.0f) * cs);
            b->a2 =        (A + 1.0f) - (A - 1.0f) * cs - beta * sn;
            break;
    }

    // Normalize by a0
    float inv_a0 = 1.0f / a0;
    b->b0 *= inv_a0;
    b->b1 *= inv_a0;
    b->b2 *= inv_a0;
    b->a1 *= inv_a0;
    b->a2 *= inv_a0;
}

float biquad_process(Biquad *b, float in) {
    // Direct Form II Transposed
    float out = b->b0 * in + b->z1;
    b->z1 = b->b1 * in - b->a1 * out + b->z2;
    b->z2 = b->b2 * in - b->a2 * out;
    return out;
}
