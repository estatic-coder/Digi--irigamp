#ifndef GUITAR_ENGINE_H
#define GUITAR_ENGINE_H

#include "../dsp/dsp_types.h"
#include "../dsp/biquad.h"
#include "../dsp/amp_sim.h"
#include "../dsp/pedals.h"
#include "../dsp/ir_convolver.h"
#include "../dsp/tuner.h"
#include "../dsp/metronome.h"
#include "../dsp/recorder.h"
#include "../dsp/looper.h"
#include "../dsp/backing_player.h"
#include <stdatomic.h>

#define SCOPE_WAVEFORM_POINTS 64
#define INPUT_TEST_BUF_SECONDS 2
#define INPUT_TEST_MAX_SAMPLES (48000 * INPUT_TEST_BUF_SECONDS)

typedef enum {
    CAL_PHASE_IDLE = 0,
    CAL_PHASE_NOISE_FLOOR = 1,
    CAL_PHASE_PLAY_NOTES = 2,
    CAL_PHASE_COMPLETE = 3
} CalibrationPhase;

typedef enum {
    TEST_INPUT_IDLE = 0,
    TEST_INPUT_CAPTURING = 1,
    TEST_INPUT_PLAYING_BACK = 2
} TestInputState;

typedef struct {
    float sample_rate;
    int buffer_size;

    Preset current_preset;

    // Signal Conditioning & iRig TRRS Anti-Feedback Guard
    Biquad dc_blocker;
    Biquad hum_notch_50;
    Biquad hum_notch_60;
    Biquad fb_squeal_notch;
    Biquad fb_ultrasonic_lpf;
    bool hum_50hz_enabled;
    bool hum_60hz_enabled;

    // Safe Software Direct Monitoring (off by default to prevent TRRS crosstalk loop)
    bool direct_monitor_enabled;
    float direct_monitor_gain;

    // DSP Processors
    AmpSim amp;
    PedalBoard pedals;
    IRConvolver convolver;
    GuitarTuner tuner;
    Metronome metronome;
    AudioRecorder recorder;
    GuitarLooper looper;
    BackingPlayer backing_player;
    bool record_dry_di; // False = Record Processed Amp Rig, True = Record Clean Guitar DI

    // Telemetry & Meters
    float in_peak_db;
    float in_rms_db;
    float in_dc_offset;
    bool signal_present;
    float out_peak_db;
    float out_rms_db;
    bool in_clipping;
    bool out_clipping;
    float scope_waveform[SCOPE_WAVEFORM_POINTS];

    // Parameter smoothing targets
    float target_in_gain;
    float current_in_gain;
    float target_out_master;
    float current_out_master;
    float input_gain_db;
    float master_vol_db;

    // Non-blocking RT calibration accumulators
    atomic_int cal_phase;
    double cal_sum_raw;
    double cal_noise_sq;
    float cal_noise_peak;
    uint64_t cal_noise_samples;
    double cal_play_sq;
    float cal_play_peak;
    uint64_t cal_play_samples;
    uint32_t cal_clip_events;

    // Pre-allocated non-RT 2s input test capture/playback buffer
    float *test_cap_buf;
    int test_cap_capacity;
    int test_cap_pos;
    atomic_int test_input_state;
    float test_peak_db;
    float test_rms_db;

    // Non-blocking RT playback output test chime (bypasses input/gate)
    atomic_int test_output_samples_left;
    float test_output_phase;
} GuitarEngine;

void guitar_engine_init(GuitarEngine *eng, float sample_rate, int buffer_size);
void guitar_engine_cleanup(GuitarEngine *eng);

void guitar_engine_set_input_gain(GuitarEngine *eng, float gain_db);
void guitar_engine_set_master_volume(GuitarEngine *eng, float vol_db);
void guitar_engine_set_amp_params(GuitarEngine *eng, const AmpParameters *p);
void guitar_engine_set_effect_params(GuitarEngine *eng, EffectType type, const EffectParameters *p);
void guitar_engine_set_effect_order(GuitarEngine *eng, const int *order, int amp_pos);
void guitar_engine_set_cabinet(GuitarEngine *eng, int ir_index, const char *custom_path, bool bypass);
void guitar_engine_set_cab_room(GuitarEngine *eng, int mic_type, float off_axis, float distance, float room_mix);
void guitar_engine_set_dual_mics(GuitarEngine *eng,
                                 int m1_type, float m1_axis, float m1_dist, float m1_lvl, float m1_pan,
                                 int m2_type, float m2_axis, float m2_dist, float m2_lvl, float m2_pan,
                                 float room_mix);
void guitar_engine_set_feedback_guard(GuitarEngine *eng, bool enabled);
void guitar_engine_set_hum_reduction(GuitarEngine *eng, bool hz50_enabled, bool hz60_enabled);
void guitar_engine_set_direct_monitor(GuitarEngine *eng, bool enabled, float gain_linear);
void guitar_engine_load_preset(GuitarEngine *eng, const Preset *p, const char *ir_path);
float guitar_engine_calibrate_noise_gate(GuitarEngine *eng);

// Input calibration & input test controls (RT-safe handshakes)
void guitar_engine_cal_start_noise(GuitarEngine *eng);
void guitar_engine_cal_start_play(GuitarEngine *eng);
void guitar_engine_cal_finish(GuitarEngine *eng, int cur_cap_vol, int max_cap_vol,
                              float *out_noise_db, float *out_play_peak_db,
                              float *out_play_rms_db, float *out_dc_offset,
                              bool *out_clipped, bool *out_sig_present,
                              int *out_rec_alsa_step, float *out_rec_in_trim_db);
void guitar_engine_start_test_input(GuitarEngine *eng);
void guitar_engine_start_test_output(GuitarEngine *eng);

void guitar_engine_process_block(GuitarEngine *eng, const float *in, float *out_l, float *out_r, int frames);

#endif // GUITAR_ENGINE_H
