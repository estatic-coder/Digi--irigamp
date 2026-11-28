#ifndef AMP_SIM_H
#define AMP_SIM_H

#include "dsp_types.h"
#include "biquad.h"
#include "tonestack.h"

typedef struct {
    AmpParameters params;
    float sample_rate;

    // Pre-filtering (tightens bass or shapes presence before saturation)
    Biquad pre_lowcut;
    Biquad pre_bright;
    Biquad pre_mid_boost;

    // Post-filtering & Tonestack
    ToneStack tonestack;
    Biquad post_de_harsh;

    // Dynamic power amp sag
    float sag_env;
} AmpSim;

void amp_sim_init(AmpSim *amp, float sample_rate);
void amp_sim_set_params(AmpSim *amp, const AmpParameters *params);
float amp_sim_process(AmpSim *amp, float in);

#endif // AMP_SIM_H
