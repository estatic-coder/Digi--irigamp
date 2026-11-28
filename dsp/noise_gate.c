#include "noise_gate.h"
#include <math.h>

void noise_gate_init(NoiseGate *ng, float sample_rate) {
    ng->sample_rate = sample_rate;
    ng->env = 0.0f;
    ng->gain = 0.0f;
    ng->hold_timer = 0;
    noise_gate_set_params(ng, -55.0f, 1.0f, 20.0f, 60.0f);
}

void noise_gate_set_params(NoiseGate *ng, float thresh_db, float attack_ms, float hold_ms, float release_ms) {
    ng->threshold_db = thresh_db;
    ng->attack_ms = attack_ms;
    ng->hold_ms = hold_ms;
    ng->release_ms = release_ms;

    ng->attack_coeff = expf(-1.0f / (attack_ms * 0.001f * ng->sample_rate));
    ng->release_coeff = expf(-1.0f / (release_ms * 0.001f * ng->sample_rate));
    ng->hold_samples = (int)(hold_ms * 0.001f * ng->sample_rate);
}

float noise_gate_process(NoiseGate *ng, float in) {
    float abs_in = fabsf(in);
    // Envelope follower
    if (abs_in > ng->env) {
        ng->env = abs_in + ng->attack_coeff * (ng->env - abs_in);
    } else {
        ng->env = abs_in + ng->release_coeff * (ng->env - abs_in);
    }

    float env_db = 20.0f * log10f(ng->env + 1e-6f);
    float target_gain = 0.0f;

    // Hysteresis: +3dB threshold for closing to prevent chattering
    if (env_db > ng->threshold_db) {
        target_gain = 1.0f;
        ng->hold_timer = ng->hold_samples;
    } else if (ng->hold_timer > 0) {
        target_gain = 1.0f;
        ng->hold_timer--;
    } else {
        // Smooth downward expander
        target_gain = 0.0f;
    }

    // Smooth gain changes
    if (target_gain > ng->gain) {
        ng->gain += (1.0f - ng->attack_coeff) * (target_gain - ng->gain);
    } else {
        ng->gain += (1.0f - ng->release_coeff) * (target_gain - ng->gain);
    }

    return in * ng->gain;
}
