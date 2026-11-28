#ifndef PEDALS_H
#define PEDALS_H

#include "dsp_types.h"
#include "biquad.h"
#include "noise_gate.h"
#include "compressor.h"

#define CHORUS_BUFFER_SIZE 4096
#define FLANGER_BUFFER_SIZE 4096
#define DELAY_BUFFER_SIZE 96000
#define REVERB_NUM_COMBS 8
#define REVERB_NUM_ALLPASS 4

typedef struct {
    float sample_rate;

    // Pedals state
    NoiseGate noise_gate;
    Compressor compressor;

    // Overdrive (TS style)
    Biquad od_pre_mid;
    Biquad od_tone_filter;

    // Distortion (RAT style)
    Biquad dist_pre_filter;
    Biquad dist_tone_filter;

    // Fuzz
    Biquad fuzz_post_filter;

    // 5-Band Equalizer
    Biquad eq_bands[5];

    // Wah
    Biquad wah_bandpass;
    float wah_env;

    // Modulation: Chorus
    float chorus_buffer[CHORUS_BUFFER_SIZE];
    int chorus_write_pos;
    float chorus_lfo_phase;

    // Modulation: Flanger
    float flanger_buffer[FLANGER_BUFFER_SIZE];
    int flanger_write_pos;
    float flanger_lfo_phase;
    float flanger_feedback_sample;

    // Modulation: Phaser (4 all-pass stages)
    float phaser_lfo_phase;
    Biquad phaser_stages[4];
    float phaser_feedback_sample;

    // Delay
    float delay_buffer[DELAY_BUFFER_SIZE];
    int delay_write_pos;
    Biquad delay_damp_filter;

    // Reverb (Freeverb / Schroeder)
    float *reverb_comb_buffers[REVERB_NUM_COMBS];
    int reverb_comb_lengths[REVERB_NUM_COMBS];
    int reverb_comb_indices[REVERB_NUM_COMBS];
    float reverb_comb_feedback[REVERB_NUM_COMBS];
    float reverb_comb_filter_store[REVERB_NUM_COMBS];

    float *reverb_allpass_buffers[REVERB_NUM_ALLPASS];
    int reverb_allpass_lengths[REVERB_NUM_ALLPASS];
    int reverb_allpass_indices[REVERB_NUM_ALLPASS];

    // Parameter caches to avoid recomputing trig coefficients on every sample
    float cached_ng_thresh, cached_ng_att, cached_ng_hold, cached_ng_rel;
    float cached_comp_thresh, cached_comp_ratio, cached_comp_att, cached_comp_rel, cached_comp_makeup;
    float cached_od_tone;
    float cached_dist_filter;
    float cached_eq_gains[5];
    float cached_delay_damp;
    int wah_ctrl_decim;
    int phaser_ctrl_decim;
} PedalBoard;

void pedalboard_init(PedalBoard *pb, float sample_rate);
void pedalboard_cleanup(PedalBoard *pb);

// Individual pedal processors
float pedal_noise_gate(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_compressor(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_overdrive(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_distortion(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_fuzz(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_wah(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_equalizer(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_chorus(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_flanger(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_phaser(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_delay(PedalBoard *pb, float in, const EffectParameters *p);
float pedal_reverb(PedalBoard *pb, float in, const EffectParameters *p);

float pedalboard_process_effect(PedalBoard *pb, EffectType type, float in, const EffectParameters *p);

#endif // PEDALS_H
