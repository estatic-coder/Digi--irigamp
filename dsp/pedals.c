#include "pedals.h"
#include "waveshaper.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const int default_comb_lengths[REVERB_NUM_COMBS] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static const int default_allpass_lengths[REVERB_NUM_ALLPASS] = {556, 441, 341, 225};

void pedalboard_init(PedalBoard *pb, float sample_rate) {
    memset(pb, 0, sizeof(PedalBoard));
    pb->sample_rate = sample_rate;

    noise_gate_init(&pb->noise_gate, sample_rate);
    compressor_init(&pb->compressor, sample_rate);

    biquad_configure(&pb->od_pre_mid, BIQUAD_PEAK, 720.0f, sample_rate, 1.2f, 6.0f);
    biquad_configure(&pb->od_tone_filter, BIQUAD_LOWPASS, 3500.0f, sample_rate, 0.707f, 0.0f);
    pb->cached_od_tone = -999.0f;

    biquad_configure(&pb->dist_pre_filter, BIQUAD_HIGHPASS, 300.0f, sample_rate, 0.707f, 0.0f);
    biquad_configure(&pb->dist_tone_filter, BIQUAD_LOWPASS, 3000.0f, sample_rate, 0.707f, 0.0f);
    pb->cached_dist_filter = -999.0f;

    biquad_configure(&pb->fuzz_post_filter, BIQUAD_LOWPASS, 2500.0f, sample_rate, 0.707f, 0.0f);

    const float eq_freqs[5] = {100.0f, 250.0f, 630.0f, 1600.0f, 4000.0f};
    for (int i = 0; i < 5; i++) {
        biquad_configure(&pb->eq_bands[i], BIQUAD_PEAK, eq_freqs[i], sample_rate, 1.2f, 0.0f);
        pb->cached_eq_gains[i] = 0.0f;
    }

    biquad_configure(&pb->wah_bandpass, BIQUAD_BANDPASS, 800.0f, sample_rate, 4.0f, 0.0f);
    pb->wah_env = 0.0f;

    biquad_configure(&pb->delay_damp_filter, BIQUAD_LOWPASS, 4500.0f, sample_rate, 0.707f, 0.0f);
    pb->cached_delay_damp = -999.0f;
    pb->cached_ng_thresh = -999.0f;
    pb->cached_comp_thresh = -999.0f;

    float scale = sample_rate / 44100.0f;
    for (int i = 0; i < REVERB_NUM_COMBS; i++) {
        int len = (int)(default_comb_lengths[i] * scale);
        pb->reverb_comb_lengths[i] = len;
        pb->reverb_comb_buffers[i] = calloc((size_t)len, sizeof(float));
        pb->reverb_comb_feedback[i] = 0.84f;
    }
    for (int i = 0; i < REVERB_NUM_ALLPASS; i++) {
        int len = (int)(default_allpass_lengths[i] * scale);
        pb->reverb_allpass_lengths[i] = len;
        pb->reverb_allpass_buffers[i] = calloc((size_t)len, sizeof(float));
    }
}

void pedalboard_cleanup(PedalBoard *pb) {
    for (int i = 0; i < REVERB_NUM_COMBS; i++) {
        free(pb->reverb_comb_buffers[i]);
        pb->reverb_comb_buffers[i] = NULL;
    }
    for (int i = 0; i < REVERB_NUM_ALLPASS; i++) {
        free(pb->reverb_allpass_buffers[i]);
        pb->reverb_allpass_buffers[i] = NULL;
    }
}

float pedal_noise_gate(PedalBoard *pb, float in, const EffectParameters *p) {
    float thresh = (p->param[0] == 0.0f) ? -55.0f : p->param[0];
    float attack = (p->param[1] <= 0.05f) ? 1.0f : p->param[1];
    float hold   = (p->param[2] <= 0.1f) ? 20.0f : p->param[2];
    float rel    = (p->param[3] <= 0.5f) ? 60.0f : p->param[3];
    if (thresh != pb->cached_ng_thresh || attack != pb->cached_ng_att ||
        hold != pb->cached_ng_hold || rel != pb->cached_ng_rel) {
        noise_gate_set_params(&pb->noise_gate, thresh, attack, hold, rel);
        pb->cached_ng_thresh = thresh;
        pb->cached_ng_att = attack;
        pb->cached_ng_hold = hold;
        pb->cached_ng_rel = rel;
    }
    return noise_gate_process(&pb->noise_gate, in);
}

float pedal_compressor(PedalBoard *pb, float in, const EffectParameters *p) {
    float thresh = (p->param[0] == 0.0f) ? -20.0f : p->param[0];
    float ratio  = (p->param[1] < 1.0f) ? 3.0f : p->param[1];
    float attack = (p->param[2] <= 0.1f) ? 10.0f : p->param[2];
    float rel    = (p->param[3] <= 1.0f) ? 100.0f : p->param[3];
    float makeup = p->param[4];
    if (thresh != pb->cached_comp_thresh || ratio != pb->cached_comp_ratio ||
        attack != pb->cached_comp_att || rel != pb->cached_comp_rel ||
        makeup != pb->cached_comp_makeup) {
        compressor_set_params(&pb->compressor, thresh, ratio, attack, rel, makeup);
        pb->cached_comp_thresh = thresh;
        pb->cached_comp_ratio = ratio;
        pb->cached_comp_att = attack;
        pb->cached_comp_rel = rel;
        pb->cached_comp_makeup = makeup;
    }
    return compressor_process(&pb->compressor, in);
}

float pedal_overdrive(PedalBoard *pb, float in, const EffectParameters *p) {
    float drive = p->param[0] * 1.5f + 1.0f;
    float tone_freq = 1500.0f + p->param[1] * 400.0f;
    float level = (p->param[2] <= 0.01f ? 5.0f : p->param[2]) / 5.0f;

    if (fabsf(tone_freq - pb->cached_od_tone) > 1.0f) {
        biquad_configure(&pb->od_tone_filter, BIQUAD_LOWPASS, tone_freq, pb->sample_rate, 0.707f, 0.0f);
        pb->cached_od_tone = tone_freq;
    }

    float s = biquad_process(&pb->od_pre_mid, in);
    s = waveshaper_overdrive(s, drive);
    s = biquad_process(&pb->od_tone_filter, s);
    return s * level;
}

float pedal_distortion(PedalBoard *pb, float in, const EffectParameters *p) {
    float gain = p->param[0] * 2.5f + 1.0f;
    float filter_freq = 5000.0f - p->param[1] * 350.0f;
    if (filter_freq < 1000.0f) filter_freq = 1000.0f;
    float level = (p->param[2] <= 0.01f ? 5.0f : p->param[2]) / 5.0f;

    if (fabsf(filter_freq - pb->cached_dist_filter) > 1.0f) {
        biquad_configure(&pb->dist_tone_filter, BIQUAD_LOWPASS, filter_freq, pb->sample_rate, 0.707f, 0.0f);
        pb->cached_dist_filter = filter_freq;
    }

    float s = biquad_process(&pb->dist_pre_filter, in);
    s = waveshaper_distortion(s, gain);
    s = biquad_process(&pb->dist_tone_filter, s);
    return s * level;
}

float pedal_fuzz(PedalBoard *pb, float in, const EffectParameters *p) {
    float fuzz = p->param[0] * 3.0f + 1.0f;
    float bias = (p->param[1] - 5.0f) * 0.03f;
    float level = (p->param[2] <= 0.01f ? 5.0f : p->param[2]) / 5.0f;

    float s = waveshaper_fuzz(in + bias, fuzz);
    s = biquad_process(&pb->fuzz_post_filter, s);
    return s * level;
}

float pedal_wah(PedalBoard *pb, float in, const EffectParameters *p) {
    float pos = p->param[0] / 10.0f;
    float auto_sens = p->param[1] / 10.0f;
    float q = 2.0f + (p->param[2] / 10.0f) * 6.0f;

    pb->wah_env = fabsf(in) * 0.01f + pb->wah_env * 0.99f;
    if ((pb->wah_ctrl_decim++ & 15) == 0) {
        float dyn_pos = pos + pb->wah_env * auto_sens * 3.0f;
        if (dyn_pos > 1.0f) dyn_pos = 1.0f;
        float center_freq = 350.0f * powf(2000.0f / 350.0f, dyn_pos);
        biquad_configure(&pb->wah_bandpass, BIQUAD_BANDPASS, center_freq, pb->sample_rate, q, 0.0f);
    }

    float filtered = biquad_process(&pb->wah_bandpass, in) * (q * 0.5f);
    return in * 0.2f + filtered * 0.8f;
}

float pedal_equalizer(PedalBoard *pb, float in, const EffectParameters *p) {
    const float freqs[5] = {100.0f, 250.0f, 630.0f, 1600.0f, 4000.0f};
    float s = in;
    for (int i = 0; i < 5; i++) {
        float gain_db = p->param[i];
        if (fabsf(gain_db - pb->cached_eq_gains[i]) > 0.05f) {
            biquad_configure(&pb->eq_bands[i], BIQUAD_PEAK, freqs[i], pb->sample_rate, 1.4f, gain_db);
            pb->cached_eq_gains[i] = gain_db;
        }
        s = biquad_process(&pb->eq_bands[i], s);
    }
    return s;
}

float pedal_chorus(PedalBoard *pb, float in, const EffectParameters *p) {
    float rate = 0.1f + (p->param[0] / 10.0f) * 4.0f;
    float depth = (p->param[1] / 10.0f) * 0.003f * pb->sample_rate;
    float mix = (p->param[2] <= 0.01f ? 5.0f : p->param[2]) / 10.0f;

    pb->chorus_buffer[pb->chorus_write_pos] = in;
    pb->chorus_lfo_phase += 2.0f * (float)M_PI * rate / pb->sample_rate;
    if (pb->chorus_lfo_phase > 2.0f * (float)M_PI) pb->chorus_lfo_phase -= 2.0f * (float)M_PI;

    float delay_offset = 0.015f * pb->sample_rate + sinf(pb->chorus_lfo_phase) * depth;
    float read_pos = (float)pb->chorus_write_pos - delay_offset;
    if (read_pos < 0.0f) read_pos += CHORUS_BUFFER_SIZE;

    int idx0 = (int)read_pos % CHORUS_BUFFER_SIZE;
    int idx1 = (idx0 + 1) % CHORUS_BUFFER_SIZE;
    float frac = read_pos - (int)read_pos;
    float delayed = pb->chorus_buffer[idx0] * (1.0f - frac) + pb->chorus_buffer[idx1] * frac;

    pb->chorus_write_pos = (pb->chorus_write_pos + 1) % CHORUS_BUFFER_SIZE;
    return in * (1.0f - mix * 0.5f) + delayed * mix;
}

float pedal_flanger(PedalBoard *pb, float in, const EffectParameters *p) {
    float rate = 0.05f + (p->param[0] / 10.0f) * 2.0f;
    float depth = (p->param[1] / 10.0f) * 0.002f * pb->sample_rate;
    float fb = (p->param[2] / 10.0f) * 0.75f;
    float mix = (p->param[3] <= 0.01f ? 5.0f : p->param[3]) / 10.0f;

    pb->flanger_buffer[pb->flanger_write_pos] = in + pb->flanger_feedback_sample * fb;
    pb->flanger_lfo_phase += 2.0f * (float)M_PI * rate / pb->sample_rate;
    if (pb->flanger_lfo_phase > 2.0f * (float)M_PI) pb->flanger_lfo_phase -= 2.0f * (float)M_PI;

    float delay_offset = 0.0015f * pb->sample_rate + (sinf(pb->flanger_lfo_phase) + 1.0f) * 0.5f * depth;
    float read_pos = (float)pb->flanger_write_pos - delay_offset;
    if (read_pos < 0.0f) read_pos += FLANGER_BUFFER_SIZE;

    int idx0 = (int)read_pos % FLANGER_BUFFER_SIZE;
    int idx1 = (idx0 + 1) % FLANGER_BUFFER_SIZE;
    float frac = read_pos - (int)read_pos;
    float delayed = pb->flanger_buffer[idx0] * (1.0f - frac) + pb->flanger_buffer[idx1] * frac;

    pb->flanger_feedback_sample = delayed;
    pb->flanger_write_pos = (pb->flanger_write_pos + 1) % FLANGER_BUFFER_SIZE;
    return in * (1.0f - mix * 0.5f) + delayed * mix;
}

float pedal_phaser(PedalBoard *pb, float in, const EffectParameters *p) {
    float rate = 0.1f + (p->param[0] / 10.0f) * 3.5f;
    float depth = p->param[1] / 10.0f;
    float fb = (p->param[2] / 10.0f) * 0.65f;
    float mix = (p->param[3] <= 0.01f ? 5.0f : p->param[3]) / 10.0f;

    pb->phaser_lfo_phase += 2.0f * (float)M_PI * rate / pb->sample_rate;
    if (pb->phaser_lfo_phase > 2.0f * (float)M_PI) pb->phaser_lfo_phase -= 2.0f * (float)M_PI;

    if ((pb->phaser_ctrl_decim++ & 15) == 0) {
        float lfo = (sinf(pb->phaser_lfo_phase) + 1.0f) * 0.5f;
        float sweep_freq = 400.0f * powf(3500.0f / 400.0f, lfo * depth);
        for (int i = 0; i < 4; i++) {
            biquad_configure(&pb->phaser_stages[i], BIQUAD_NOTCH, sweep_freq * (1.0f + i * 0.25f), pb->sample_rate, 1.0f, 0.0f);
        }
    }

    float s = in + pb->phaser_feedback_sample * fb;
    for (int i = 0; i < 4; i++) {
        s = biquad_process(&pb->phaser_stages[i], s);
    }
    pb->phaser_feedback_sample = s;
    return in * (1.0f - mix * 0.5f) + s * mix;
}

float pedal_delay(PedalBoard *pb, float in, const EffectParameters *p) {
    float time_ms = (p->param[0] <= 1.0f) ? 350.0f : p->param[0];
    float fb = (p->param[1] / 10.0f) * 0.85f;
    float damp_freq = 2000.0f + p->param[2] * 400.0f;
    float mix = (p->param[3] <= 0.01f ? 3.5f : p->param[3]) / 10.0f;

    if (fabsf(damp_freq - pb->cached_delay_damp) > 1.0f) {
        biquad_configure(&pb->delay_damp_filter, BIQUAD_LOWPASS, damp_freq, pb->sample_rate, 0.707f, 0.0f);
        pb->cached_delay_damp = damp_freq;
    }

    int delay_samples = (int)(time_ms * 0.001f * pb->sample_rate);
    if (delay_samples >= DELAY_BUFFER_SIZE) delay_samples = DELAY_BUFFER_SIZE - 1;
    if (delay_samples < 1) delay_samples = 1;

    int read_pos = pb->delay_write_pos - delay_samples;
    if (read_pos < 0) read_pos += DELAY_BUFFER_SIZE;

    float delayed = pb->delay_buffer[read_pos];
    float filtered_delay = biquad_process(&pb->delay_damp_filter, delayed);

    pb->delay_buffer[pb->delay_write_pos] = in + filtered_delay * fb;
    pb->delay_write_pos = (pb->delay_write_pos + 1) % DELAY_BUFFER_SIZE;
    return in + filtered_delay * mix;
}

float pedal_reverb(PedalBoard *pb, float in, const EffectParameters *p) {
    float size = 0.7f + (p->param[0] / 10.0f) * 0.25f;
    float damp = (p->param[1] / 10.0f) * 0.4f;
    float mix = (p->param[3] <= 0.01f ? 3.0f : p->param[3]) / 10.0f;

    float out_sum = 0.0f;
    for (int i = 0; i < REVERB_NUM_COMBS; i++) {
        int idx = pb->reverb_comb_indices[i];
        float buf_out = pb->reverb_comb_buffers[i][idx];
        pb->reverb_comb_filter_store[i] = buf_out * (1.0f - damp) + pb->reverb_comb_filter_store[i] * damp;
        pb->reverb_comb_buffers[i][idx] = in + pb->reverb_comb_filter_store[i] * (pb->reverb_comb_feedback[i] * size);
        pb->reverb_comb_indices[i] = (idx + 1) % pb->reverb_comb_lengths[i];
        out_sum += buf_out;
    }
    out_sum *= 0.125f;

    float diff = out_sum;
    for (int i = 0; i < REVERB_NUM_ALLPASS; i++) {
        int idx = pb->reverb_allpass_indices[i];
        float buf_out = pb->reverb_allpass_buffers[i][idx];
        pb->reverb_allpass_buffers[i][idx] = diff + buf_out * 0.5f;
        diff = -diff + buf_out;
        pb->reverb_allpass_indices[i] = (idx + 1) % pb->reverb_allpass_lengths[i];
    }

    return in * (1.0f - mix * 0.5f) + diff * mix;
}

float pedalboard_process_effect(PedalBoard *pb, EffectType type, float in, const EffectParameters *p) {
    if (!p->enabled) return in;

    switch (type) {
        case EFFECT_NOISE_GATE: return pedal_noise_gate(pb, in, p);
        case EFFECT_COMPRESSOR: return pedal_compressor(pb, in, p);
        case EFFECT_OVERDRIVE:  return pedal_overdrive(pb, in, p);
        case EFFECT_DISTORTION: return pedal_distortion(pb, in, p);
        case EFFECT_FUZZ:       return pedal_fuzz(pb, in, p);
        case EFFECT_WAH:        return pedal_wah(pb, in, p);
        case EFFECT_EQUALIZER:  return pedal_equalizer(pb, in, p);
        case EFFECT_CHORUS:     return pedal_chorus(pb, in, p);
        case EFFECT_FLANGER:    return pedal_flanger(pb, in, p);
        case EFFECT_PHASER:     return pedal_phaser(pb, in, p);
        case EFFECT_DELAY:      return pedal_delay(pb, in, p);
        case EFFECT_REVERB:     return pedal_reverb(pb, in, p);
        default: return in;
    }
}
