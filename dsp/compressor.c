#include "compressor.h"
#include <math.h>

void compressor_init(Compressor *c, float sample_rate) {
    c->sample_rate = sample_rate;
    c->env_db = -96.0f;
    compressor_set_params(c, -20.0f, 4.0f, 10.0f, 100.0f, 3.0f);
}

void compressor_set_params(Compressor *c, float thresh_db, float ratio, float attack_ms, float release_ms, float makeup_db) {
    c->threshold_db = thresh_db;
    c->ratio = (ratio < 1.0f) ? 1.0f : ratio;
    c->attack_ms = attack_ms;
    c->release_ms = release_ms;
    c->makeup_gain_db = makeup_db;

    c->attack_coeff = expf(-1.0f / (attack_ms * 0.001f * c->sample_rate));
    c->release_coeff = expf(-1.0f / (release_ms * 0.001f * c->sample_rate));
}

float compressor_process(Compressor *c, float in) {
    float abs_in = fabsf(in);
    float in_db = 20.0f * log10f(abs_in + 1e-6f);

    if (in_db > c->env_db) {
        c->env_db = in_db + c->attack_coeff * (c->env_db - in_db);
    } else {
        c->env_db = in_db + c->release_coeff * (c->env_db - in_db);
    }

    float gr_db = 0.0f;
    if (c->env_db > c->threshold_db) {
        gr_db = (c->threshold_db - c->env_db) * (1.0f - 1.0f / c->ratio);
    }

    float total_gain_db = gr_db + c->makeup_gain_db;
    float gain = powf(10.0f, total_gain_db / 20.0f);

    return in * gain;
}
