#include "guitar_engine.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

void guitar_engine_init(GuitarEngine *eng, float sample_rate, int buffer_size) {
    memset(eng, 0, sizeof(GuitarEngine));
    eng->sample_rate = sample_rate;
    eng->buffer_size = buffer_size;

    // 22 Hz sub-sonic HPF safely strips VREF_80 electret DC bias while leaving E1 (82 Hz) & 7-string B0 (61 Hz) intact
    biquad_configure(&eng->dc_blocker, BIQUAD_HIGHPASS, 22.0f, sample_rate, 0.707f, 0.0f);
    biquad_configure(&eng->hum_notch_50, BIQUAD_NOTCH, 50.0f, sample_rate, 5.0f, 0.0f);
    biquad_configure(&eng->hum_notch_60, BIQUAD_NOTCH, 60.0f, sample_rate, 5.0f, 0.0f);
    // TRRS crosstalk anti-squeal filters (active when feedback_guard is enabled)
    biquad_configure(&eng->fb_squeal_notch, BIQUAD_PEAK, 3900.0f, sample_rate, 3.5f, -9.0f);
    biquad_configure(&eng->fb_ultrasonic_lpf, BIQUAD_LOWPASS, 7800.0f, sample_rate, 0.707f, 0.0f);
    eng->hum_50hz_enabled = false;
    eng->hum_60hz_enabled = false;
    eng->direct_monitor_enabled = false;
    eng->direct_monitor_gain = 0.50f;

    amp_sim_init(&eng->amp, sample_rate);
    pedalboard_init(&eng->pedals, sample_rate);
    ir_convolver_init(&eng->convolver);
    ir_convolver_set_sample_rate(&eng->convolver, sample_rate);
    tuner_init(&eng->tuner, sample_rate);
    metronome_init(&eng->metronome, sample_rate);
    recorder_init(&eng->recorder, (uint32_t)sample_rate);
    looper_init(&eng->looper, sample_rate);
    backing_player_init(&eng->backing_player, sample_rate);
    eng->record_dry_di = false;

    eng->target_in_gain = 1.0f;
    eng->current_in_gain = 1.0f;
    eng->target_out_master = 1.0f;
    eng->current_out_master = 1.0f;
    eng->in_peak_db = -96.0f;
    eng->out_peak_db = -96.0f;
    eng->in_rms_db = -96.0f;
    eng->out_rms_db = -96.0f;

    atomic_init(&eng->cal_phase, CAL_PHASE_IDLE);
    atomic_init(&eng->test_input_state, TEST_INPUT_IDLE);
    atomic_init(&eng->test_output_samples_left, 0);
    eng->test_output_phase = 0.0f;
    eng->test_cap_capacity = (int)(sample_rate * INPUT_TEST_BUF_SECONDS);
    if (eng->test_cap_capacity < 48000) eng->test_cap_capacity = 48000;
    eng->test_cap_buf = calloc((size_t)eng->test_cap_capacity, sizeof(float));

    for (int i = 0; i < EFFECT_COUNT; i++) {
        eng->current_preset.effect_order[i] = i;
    }
    eng->current_preset.amp_chain_pos = 7; // Pre: Gate..EQ (0..6), Post: Chorus..Reverb (7..11)
    eng->current_preset.feedback_guard = true;
}

void guitar_engine_cleanup(GuitarEngine *eng) {
    if (eng->recorder.is_recording) {
        recorder_stop(&eng->recorder);
    }
    ringbuffer_free(&eng->recorder.rb);
    looper_cleanup(&eng->looper);
    backing_player_cleanup(&eng->backing_player);
    pedalboard_cleanup(&eng->pedals);
    ir_convolver_cleanup(&eng->convolver);
    if (eng->test_cap_buf) {
        free(eng->test_cap_buf);
        eng->test_cap_buf = NULL;
    }
}

void guitar_engine_set_input_gain(GuitarEngine *eng, float gain_db) {
    eng->input_gain_db = gain_db;
    eng->current_preset.input_gain = gain_db;
    eng->target_in_gain = powf(10.0f, gain_db / 20.0f);
}

void guitar_engine_set_master_volume(GuitarEngine *eng, float vol_db) {
    eng->master_vol_db = vol_db;
    eng->current_preset.output_master = vol_db;
    eng->target_out_master = powf(10.0f, vol_db / 20.0f);
}

void guitar_engine_set_amp_params(GuitarEngine *eng, const AmpParameters *p) {
    amp_sim_set_params(&eng->amp, p);
    eng->current_preset.amp = *p;
}

void guitar_engine_set_effect_params(GuitarEngine *eng, EffectType type, const EffectParameters *p) {
    if (type >= 0 && type < EFFECT_COUNT) {
        eng->current_preset.effects[type] = *p;
    }
}

void guitar_engine_set_effect_order(GuitarEngine *eng, const int *order, int amp_pos) {
    if (!order) return;
    for (int i = 0; i < EFFECT_COUNT; i++) {
        if (order[i] >= 0 && order[i] < EFFECT_COUNT) {
            eng->current_preset.effect_order[i] = order[i];
        }
    }
    if (amp_pos < 0) amp_pos = 0;
    if (amp_pos > EFFECT_COUNT) amp_pos = EFFECT_COUNT;
    eng->current_preset.amp_chain_pos = amp_pos;
}

void guitar_engine_set_cabinet(GuitarEngine *eng, int ir_index, const char *custom_path, bool bypass) {
    eng->current_preset.cabinet_ir_index = ir_index;
    eng->current_preset.cabinet_bypass = bypass;
    ir_convolver_set_bypass(&eng->convolver, bypass);

    if (custom_path && strlen(custom_path) > 0) {
        ir_convolver_load_wav(&eng->convolver, custom_path);
    }
}

void guitar_engine_set_cab_room(GuitarEngine *eng, int mic_type, float off_axis, float distance, float room_mix) {
    eng->current_preset.mic_type = mic_type;
    eng->current_preset.mic_off_axis = off_axis;
    eng->current_preset.mic_distance = distance;
    eng->current_preset.room_mix = room_mix;
    ir_convolver_set_mic_room(&eng->convolver, mic_type, off_axis, distance, room_mix);
}

void guitar_engine_set_dual_mics(GuitarEngine *eng,
                                 int m1_type, float m1_axis, float m1_dist, float m1_lvl, float m1_pan,
                                 int m2_type, float m2_axis, float m2_dist, float m2_lvl, float m2_pan,
                                 float room_mix) {
    eng->current_preset.mic_type = m1_type;
    eng->current_preset.mic_off_axis = m1_axis;
    eng->current_preset.mic_distance = m1_dist;
    eng->current_preset.mic1_level = m1_lvl;
    eng->current_preset.mic1_pan = m1_pan;
    eng->current_preset.mic2_type = m2_type;
    eng->current_preset.mic2_off_axis = m2_axis;
    eng->current_preset.mic2_distance = m2_dist;
    eng->current_preset.mic2_level = m2_lvl;
    eng->current_preset.mic2_pan = m2_pan;
    eng->current_preset.room_mix = room_mix;
    ir_convolver_set_dual_mics(&eng->convolver, m1_type, m1_axis, m1_dist, m1_lvl, m1_pan,
                               m2_type, m2_axis, m2_dist, m2_lvl, m2_pan, room_mix);
}

void guitar_engine_set_feedback_guard(GuitarEngine *eng, bool enabled) {
    eng->current_preset.feedback_guard = enabled;
}

void guitar_engine_set_hum_reduction(GuitarEngine *eng, bool hz50_enabled, bool hz60_enabled) {
    eng->hum_50hz_enabled = hz50_enabled;
    eng->hum_60hz_enabled = hz60_enabled;
}

void guitar_engine_set_direct_monitor(GuitarEngine *eng, bool enabled, float gain_linear) {
    if (gain_linear < 0.0f) gain_linear = 0.0f;
    if (gain_linear > 0.75f) gain_linear = 0.75f; // Cap direct monitor below feedback threshold
    eng->direct_monitor_gain = gain_linear;
    eng->direct_monitor_enabled = enabled;
}

void guitar_engine_load_preset(GuitarEngine *eng, const Preset *p, const char *ir_path) {
    if (!p) return;
    eng->current_preset = *p;
    guitar_engine_set_input_gain(eng, p->input_gain);
    guitar_engine_set_master_volume(eng, p->output_master);
    guitar_engine_set_amp_params(eng, &p->amp);
    guitar_engine_set_cabinet(eng, p->cabinet_ir_index, ir_path, p->cabinet_bypass);
    guitar_engine_set_dual_mics(eng, p->mic_type, p->mic_off_axis, p->mic_distance, p->mic1_level, p->mic1_pan,
                                p->mic2_type, p->mic2_off_axis, p->mic2_distance, p->mic2_level, p->mic2_pan,
                                p->room_mix);
}

float guitar_engine_calibrate_noise_gate(GuitarEngine *eng) {
    // Place threshold 8 dB above observed idle RMS floor, clamped cleanly in [-70, -28] dB
    float new_thresh = eng->in_rms_db + 8.0f;
    if (new_thresh < -70.0f) new_thresh = -70.0f;
    if (new_thresh > -28.0f) new_thresh = -28.0f;
    eng->current_preset.effects[EFFECT_NOISE_GATE].enabled = true;
    eng->current_preset.effects[EFFECT_NOISE_GATE].param[0] = new_thresh;
    return new_thresh;
}

void guitar_engine_cal_start_noise(GuitarEngine *eng) {
    atomic_store_explicit(&eng->cal_phase, CAL_PHASE_IDLE, memory_order_release);
    eng->cal_sum_raw = 0.0;
    eng->cal_noise_sq = 0.0;
    eng->cal_noise_peak = 0.0f;
    eng->cal_noise_samples = 0;
    eng->cal_play_sq = 0.0;
    eng->cal_play_peak = 0.0f;
    eng->cal_play_samples = 0;
    eng->cal_clip_events = 0;
    atomic_store_explicit(&eng->cal_phase, CAL_PHASE_NOISE_FLOOR, memory_order_release);
}

void guitar_engine_cal_start_play(GuitarEngine *eng) {
    atomic_store_explicit(&eng->cal_phase, CAL_PHASE_PLAY_NOTES, memory_order_release);
}

void guitar_engine_cal_finish(GuitarEngine *eng, int cur_cap_vol, int max_cap_vol,
                              float *out_noise_db, float *out_play_peak_db,
                              float *out_play_rms_db, float *out_dc_offset,
                              bool *out_clipped, bool *out_sig_present,
                              int *out_rec_alsa_step, float *out_rec_in_trim_db) {
    atomic_store_explicit(&eng->cal_phase, CAL_PHASE_COMPLETE, memory_order_release);

    float dc = (eng->cal_noise_samples > 0)
               ? (float)(eng->cal_sum_raw / (double)eng->cal_noise_samples)
               : eng->in_dc_offset;
    float noise_rms = (eng->cal_noise_samples > 0)
                      ? (float)sqrt(eng->cal_noise_sq / (double)eng->cal_noise_samples)
                      : 1e-5f;
    float noise_db = 20.0f * log10f(noise_rms + 1e-6f);

    float play_rms = (eng->cal_play_samples > 0)
                     ? (float)sqrt(eng->cal_play_sq / (double)eng->cal_play_samples)
                     : 1e-5f;
    float play_rms_db = 20.0f * log10f(play_rms + 1e-6f);
    float play_peak_db = 20.0f * log10f(eng->cal_play_peak + 1e-6f);
    bool clipped = (eng->cal_clip_events > 0 || play_peak_db >= -0.3f);
    bool sig_present = (play_peak_db > noise_db + 10.0f) && (play_peak_db > -55.0f);

    // Target clean guitar peak headroom at -12 dBFS (leaving 12 dB crest headroom above transients)
    float target_peak_db = -12.0f;
    float delta_db = sig_present ? (target_peak_db - play_peak_db) : 0.0f;
    if (clipped) {
        // Pull capture gain back cleanly if clipping occurred
        delta_db = (delta_db < -6.0f) ? delta_db : -6.0f;
    }

    int rec_step = cur_cap_vol;
    float rec_trim = 0.0f;
    if (max_cap_vol > 0 && cur_cap_vol >= 0) {
        // Realtek HDA Capture Volume is ~0.75 dB per step (conservative estimate)
        int step_delta = (int)roundf(delta_db / 0.75f);
        // Clamp so we never blindly max out the preamp when no signal was played
        if (step_delta > 16) step_delta = 16;
        if (step_delta < -20) step_delta = -20;
        rec_step = cur_cap_vol + step_delta;
        int safe_max = (max_cap_vol * 80) / 100; // Leave hardware headroom
        if (rec_step < 8) rec_step = 8;
        if (rec_step > safe_max) rec_step = safe_max;
        float achieved_hw_db = (float)(rec_step - cur_cap_vol) * 0.75f;
        rec_trim = delta_db - achieved_hw_db;
        if (rec_trim > 9.0f) rec_trim = 9.0f;
        if (rec_trim < -12.0f) rec_trim = -12.0f;
    } else {
        rec_trim = delta_db;
        if (rec_trim > 12.0f) rec_trim = 12.0f;
        if (rec_trim < -15.0f) rec_trim = -15.0f;
    }

    if (out_noise_db) *out_noise_db = noise_db;
    if (out_play_peak_db) *out_play_peak_db = play_peak_db;
    if (out_play_rms_db) *out_play_rms_db = play_rms_db;
    if (out_dc_offset) *out_dc_offset = dc;
    if (out_clipped) *out_clipped = clipped;
    if (out_sig_present) *out_sig_present = sig_present;
    if (out_rec_alsa_step) *out_rec_alsa_step = rec_step;
    if (out_rec_in_trim_db) *out_rec_in_trim_db = rec_trim;
}

void guitar_engine_start_test_input(GuitarEngine *eng) {
    if (!eng->test_cap_buf) return;
    atomic_store_explicit(&eng->test_input_state, TEST_INPUT_IDLE, memory_order_release);
    eng->test_cap_pos = 0;
    eng->test_peak_db = -96.0f;
    eng->test_rms_db = -96.0f;
    atomic_store_explicit(&eng->test_input_state, TEST_INPUT_CAPTURING, memory_order_release);
}

void guitar_engine_start_test_output(GuitarEngine *eng) {
    if (!eng) return;
    int total = (int)(eng->sample_rate * 1.5f);
    if (total < 48000) total = 48000;
    eng->test_output_phase = 0.0f;
    atomic_store_explicit(&eng->test_output_samples_left, total, memory_order_release);
}

void guitar_engine_process_block(GuitarEngine *eng, const float *in, float *out_l, float *out_r, int frames) {
    double raw_sum = 0.0;
    double in_sum_sq = 0.0;
    float in_max_abs = 0.0f;
    double out_sum_sq = 0.0;
    float out_max_abs = 0.0f;

    int cal = atomic_load_explicit(&eng->cal_phase, memory_order_acquire);
    int test_st = atomic_load_explicit(&eng->test_input_state, memory_order_acquire);
    int test_out_rem = atomic_load_explicit(&eng->test_output_samples_left, memory_order_acquire);
    int test_out_total = (int)(eng->sample_rate * 1.5f);
    if (test_out_total < 48000) test_out_total = 48000;

    int amp_split = eng->current_preset.amp_chain_pos;
    if (amp_split < 0 || amp_split > EFFECT_COUNT) amp_split = 7;

    int scope_stride = frames / SCOPE_WAVEFORM_POINTS;
    if (scope_stride < 1) scope_stride = 1;
    int scope_idx = 0;

    for (int i = 0; i < frames; i++) {
        eng->current_in_gain += 0.005f * (eng->target_in_gain - eng->current_in_gain);
        eng->current_out_master += 0.005f * (eng->target_out_master - eng->current_out_master);

        float raw_sample = in[i];
        raw_sum += (double)raw_sample;

        // 1. Strip VREF_80 / iRig hardware DC offset safely
        float clean_in = biquad_process(&eng->dc_blocker, raw_sample);
        float abs_in = fabsf(clean_in);
        if (abs_in > in_max_abs) in_max_abs = abs_in;
        in_sum_sq += (double)clean_in * clean_in;

        // Non-blocking RT Calibration sampling
        if (cal == CAL_PHASE_NOISE_FLOOR) {
            eng->cal_sum_raw += (double)raw_sample;
            eng->cal_noise_sq += (double)clean_in * clean_in;
            if (abs_in > eng->cal_noise_peak) eng->cal_noise_peak = abs_in;
            eng->cal_noise_samples++;
        } else if (cal == CAL_PHASE_PLAY_NOTES) {
            eng->cal_play_sq += (double)clean_in * clean_in;
            if (abs_in > eng->cal_play_peak) eng->cal_play_peak = abs_in;
            if (abs_in >= 0.98f || fabsf(raw_sample) >= 0.985f) eng->cal_clip_events++;
            eng->cal_play_samples++;
        }

        // Capture / Playback for isolated "Test Input" button
        float test_pb_sample = 0.0f;
        if (test_st == TEST_INPUT_CAPTURING && eng->test_cap_buf) {
            eng->test_cap_buf[eng->test_cap_pos++] = clean_in;
            if (eng->test_cap_pos >= eng->test_cap_capacity) {
                double tsq = 0.0;
                float tpk = 0.0f;
                for (int k = 0; k < eng->test_cap_capacity; k++) {
                    float a = fabsf(eng->test_cap_buf[k]);
                    if (a > tpk) tpk = a;
                    tsq += (double)eng->test_cap_buf[k] * eng->test_cap_buf[k];
                }
                eng->test_peak_db = 20.0f * log10f(tpk + 1e-6f);
                eng->test_rms_db = 20.0f * log10f((float)sqrt(tsq / eng->test_cap_capacity) + 1e-6f);
                eng->test_cap_pos = 0;
                test_st = TEST_INPUT_PLAYING_BACK;
                atomic_store_explicit(&eng->test_input_state, TEST_INPUT_PLAYING_BACK, memory_order_release);
            }
        } else if (test_st == TEST_INPUT_PLAYING_BACK && eng->test_cap_buf) {
            test_pb_sample = eng->test_cap_buf[eng->test_cap_pos++];
            if (eng->test_cap_pos >= eng->test_cap_capacity) {
                eng->test_cap_pos = 0;
                test_st = TEST_INPUT_IDLE;
                atomic_store_explicit(&eng->test_input_state, TEST_INPUT_IDLE, memory_order_release);
            }
        }

        tuner_process_sample(&eng->tuner, clean_in);

        // 2. Smoothed Input Gain + Configurable Hum & Anti-Feedback Guard
        float s = clean_in * eng->current_in_gain;
        if (eng->hum_50hz_enabled) s = biquad_process(&eng->hum_notch_50, s);
        if (eng->hum_60hz_enabled) s = biquad_process(&eng->hum_notch_60, s);
        if (eng->current_preset.feedback_guard) {
            s = biquad_process(&eng->fb_squeal_notch, s);
            s = biquad_process(&eng->fb_ultrasonic_lpf, s);
        }

        // Keep safe clean conditioned signal for direct monitoring option
        float conditioned_di = s;

        // 3. Pre-Amp Effects in configurable signal chain order
        for (int e = 0; e < amp_split; e++) {
            EffectType type = (EffectType)eng->current_preset.effect_order[e];
            if (type >= 0 && type < EFFECT_COUNT) {
                s = pedalboard_process_effect(&eng->pedals, type, s, &eng->current_preset.effects[type]);
            }
        }

        // 4. Virtual Amplifier & Stereo Cabinet Room IR
        s = amp_sim_process(&eng->amp, s);
        float cab_l = s, cab_r = s;
        ir_convolver_process_stereo(&eng->convolver, s, &cab_l, &cab_r);

        // 5. Post-Amp Effects in configurable signal chain order
        float post_mono = 0.5f * (cab_l + cab_r);
        float stereo_diff = cab_l - cab_r;
        for (int e = amp_split; e < EFFECT_COUNT; e++) {
            EffectType type = (EffectType)eng->current_preset.effect_order[e];
            if (type >= 0 && type < EFFECT_COUNT) {
                post_mono = pedalboard_process_effect(&eng->pedals, type, post_mono, &eng->current_preset.effects[type]);
            }
        }

        // 6. Mix Looper, Backing Track, Metronome, optional Direct Monitor, or Test Playback
        float looped_mono = looper_process_sample(&eng->looper, post_mono);
        float track_l = 0.0f, track_r = 0.0f;
        backing_player_process_sample(&eng->backing_player, &track_l, &track_r);

        float metro = metronome_process(&eng->metronome);
        float direct_mon = eng->direct_monitor_enabled ? (conditioned_di * eng->direct_monitor_gain) : 0.0f;

        float test_tone = 0.0f;
        if (test_out_rem > 0) {
            int elapsed = test_out_total - test_out_rem;
            float freq_hz = (elapsed < test_out_total / 3) ? 440.0f :
                            ((elapsed < (test_out_total * 2) / 3) ? 554.37f : 659.25f);
            eng->test_output_phase += (2.0f * 3.14159265f * freq_hz) / eng->sample_rate;
            if (eng->test_output_phase > 6.2831853f) eng->test_output_phase -= 6.2831853f;
            float env = 1.0f;
            if (elapsed < 1200) env = (float)elapsed / 1200.0f;
            else if (test_out_rem < 2400) env = (float)test_out_rem / 2400.0f;
            test_tone = 0.25f * env * sinf(eng->test_output_phase);
            test_out_rem--;
        }

        float s_l, s_r;
        if (test_st == TEST_INPUT_CAPTURING) {
            // Mute live output during isolated 2s test-input recording to prevent headphone feedback
            s_l = 0.0f;
            s_r = 0.0f;
        } else if (test_st == TEST_INPUT_PLAYING_BACK) {
            s_l = test_pb_sample * eng->current_out_master;
            s_r = test_pb_sample * eng->current_out_master;
        } else {
            s_l = (looped_mono + stereo_diff * 0.5f + direct_mon) * eng->current_out_master + track_l + metro + test_tone;
            s_r = (looped_mono - stereo_diff * 0.5f + direct_mon) * eng->current_out_master + track_r + metro + test_tone;
        }

        // 7. Output Soft Limiter (-0.4 dBFS)
        if (s_l > 0.95f) s_l = 0.95f + 0.05f * tanhf((s_l - 0.95f) / 0.05f);
        else if (s_l < -0.95f) s_l = -0.95f - 0.05f * tanhf((-s_l - 0.95f) / 0.05f);
        if (s_r > 0.95f) s_r = 0.95f + 0.05f * tanhf((s_r - 0.95f) / 0.05f);
        else if (s_r < -0.95f) s_r = -0.95f - 0.05f * tanhf((-s_r - 0.95f) / 0.05f);

        float abs_out = fmaxf(fabsf(s_l), fabsf(s_r));
        if (abs_out > out_max_abs) out_max_abs = abs_out;
        out_sum_sq += (double)s_l * s_l;

        out_l[i] = s_l;
        out_r[i] = s_r;

        if (scope_idx < SCOPE_WAVEFORM_POINTS && (i % scope_stride) == 0) {
            eng->scope_waveform[scope_idx++] = 0.5f * (s_l + s_r);
        }
    }

    while (scope_idx < SCOPE_WAVEFORM_POINTS) {
        eng->scope_waveform[scope_idx++] = 0.0f;
    }
    atomic_store_explicit(&eng->test_output_samples_left, test_out_rem, memory_order_release);

    if (eng->recorder.is_recording) {
        recorder_write_samples(&eng->recorder, eng->record_dry_di ? in : out_l, frames);
    }

    eng->in_dc_offset = 0.85f * eng->in_dc_offset + 0.15f * (float)(raw_sum / frames);
    eng->in_peak_db = 20.0f * log10f(in_max_abs + 1e-6f);
    eng->in_rms_db = 20.0f * log10f((float)sqrt(in_sum_sq / frames) + 1e-6f);
    eng->signal_present = (eng->in_peak_db > -55.0f);
    eng->in_clipping = (in_max_abs >= 0.98f);

    eng->out_peak_db = 20.0f * log10f(out_max_abs + 1e-6f);
    eng->out_rms_db = 20.0f * log10f((float)sqrt(out_sum_sq / frames) + 1e-6f);
    eng->out_clipping = (out_max_abs >= 0.98f);
}
