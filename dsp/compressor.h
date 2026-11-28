#ifndef COMPRESSOR_H
#define COMPRESSOR_H

#include "dsp_types.h"

typedef struct {
    float threshold_db;
    float ratio;
    float attack_ms;
    float release_ms;
    float makeup_gain_db;
    float sample_rate;

    float env_db;
    float attack_coeff;
    float release_coeff;
} Compressor;

void compressor_init(Compressor *c, float sample_rate);
void compressor_set_params(Compressor *c, float thresh_db, float ratio, float attack_ms, float release_ms, float makeup_db);
float compressor_process(Compressor *c, float in);

#endif // COMPRESSOR_H
