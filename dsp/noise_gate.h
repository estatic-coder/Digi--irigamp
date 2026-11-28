#ifndef NOISE_GATE_H
#define NOISE_GATE_H

#include "dsp_types.h"

typedef struct {
    float threshold_db; // -80 to -10 dB
    float attack_ms;    // 0.1 to 10 ms
    float hold_ms;      // 1 to 200 ms
    float release_ms;   // 10 to 500 ms
    float sample_rate;

    float env;
    float gain;
    int hold_timer;
    int hold_samples;
    float attack_coeff;
    float release_coeff;
} NoiseGate;

void noise_gate_init(NoiseGate *ng, float sample_rate);
void noise_gate_set_params(NoiseGate *ng, float thresh_db, float attack_ms, float hold_ms, float release_ms);
float noise_gate_process(NoiseGate *ng, float in);

#endif // NOISE_GATE_H
