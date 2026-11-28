#include "tonestack.h"

void tonestack_init(ToneStack *ts, float sample_rate) {
    ts->sample_rate = sample_rate;
    biquad_reset(&ts->bass_shelf);
    biquad_reset(&ts->mid_peak);
    biquad_reset(&ts->treble_shelf);
    biquad_reset(&ts->presence_peak);
    tonestack_set(ts, 5.0f, 5.0f, 5.0f, 5.0f);
}

void tonestack_set(ToneStack *ts, float bass, float mid, float treble, float presence) {
    ts->bass = bass;
    ts->mid = mid;
    ts->treble = treble;
    ts->presence = presence;

    // Interactive FMV (Fender-Marshall-Vox) tone curves
    // Bass: Low shelf centered at 120 Hz, +/-12 dB
    float b_gain = (bass - 5.0f) * 2.4f;
    biquad_configure(&ts->bass_shelf, BIQUAD_LOWSHELF, 120.0f, ts->sample_rate, 0.707f, b_gain);

    // Mid: Peaking filter centered around 650 Hz with slight Q broadening on cut
    float m_gain = (mid - 5.0f) * 2.4f;
    float m_freq = 650.0f + (treble - 5.0f) * 25.0f; // slight interaction with treble
    biquad_configure(&ts->mid_peak, BIQUAD_PEAK, m_freq, ts->sample_rate, 0.9f, m_gain);

    // Treble: High shelf at 2500 Hz, +/-12 dB
    float t_gain = (treble - 5.0f) * 2.4f;
    biquad_configure(&ts->treble_shelf, BIQUAD_HIGHSHELF, 2500.0f, ts->sample_rate, 0.707f, t_gain);

    // Presence: High peak at 4200 Hz representing power-amp negative feedback adjustment
    float p_gain = (presence - 5.0f) * 2.0f;
    biquad_configure(&ts->presence_peak, BIQUAD_PEAK, 4200.0f, ts->sample_rate, 1.2f, p_gain);
}

float tonestack_process(ToneStack *ts, float in) {
    float s = in;
    s = biquad_process(&ts->bass_shelf, s);
    s = biquad_process(&ts->mid_peak, s);
    s = biquad_process(&ts->treble_shelf, s);
    s = biquad_process(&ts->presence_peak, s);
    return s;
}
