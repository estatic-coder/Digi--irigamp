#ifndef WAVESHAPER_H
#define WAVESHAPER_H

#include <math.h>

// Tube triode (12AX7) asymmetric waveshaper
static inline float waveshaper_triode(float x, float bias, float saturation) {
    float drive_x = x * saturation + bias;
    float out;
    if (drive_x >= 0.0f) {
        // Soft positive grid conduction
        out = drive_x / (1.0f + drive_x * 0.7f);
    } else {
        // Progressive negative cutoff with rich second harmonic curvature
        float abs_x = -drive_x;
        out = -abs_x / (1.0f + abs_x * 1.5f);
    }
    // Remove DC bias component from output
    return out - (bias / (1.0f + fabsf(bias) * 0.7f));
}

// Power tube pentode saturation (EL34 / 6L6)
static inline float waveshaper_pentode(float x, float drive) {
    float d = x * drive;
    // Hyperbolic tangent soft saturation
    return tanhf(d);
}

// Tube Screamer style symmetrical soft clipping with mid warmth
static inline float waveshaper_overdrive(float x, float drive) {
    float d = x * drive;
    if (d > 1.5f) return 1.0f;
    if (d < -1.5f) return -1.0f;
    // Smooth cubic polynomial saturation
    return d - (d * d * d) / 6.75f;
}

// Hard diode clipping (RAT / DS-1 style)
static inline float waveshaper_distortion(float x, float drive) {
    float d = x * drive;
    float threshold = 0.6f;
    if (d > threshold) {
        return threshold + (1.0f - threshold) * tanhf((d - threshold) / (1.0f - threshold));
    } else if (d < -threshold) {
        return -threshold - (1.0f - threshold) * tanhf((-d - threshold) / (1.0f - threshold));
    }
    return d;
}

// Germanium / Silicon Fuzz with asymmetric crossover distortion
static inline float waveshaper_fuzz(float x, float drive) {
    float d = x * drive;
    // Slight crossover dead-zone and hard asymmetric compression
    if (fabsf(d) < 0.05f) return d * 0.5f;
    float s = (d > 0.0f) ? 1.0f - expf(-d * 1.8f) : -(1.0f - expf(d * 2.8f));
    return s * 0.85f;
}

#endif // WAVESHAPER_H
