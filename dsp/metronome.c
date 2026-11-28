#include "metronome.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void metronome_init(Metronome *m, float sample_rate) {
    m->sample_rate = sample_rate;
    m->bpm = 120;
    m->beats_per_bar = 4;
    m->enabled = false;
    m->current_beat = 0;
    m->sample_counter = 0;
    m->click_samples_left = 0;
    m->samples_per_beat = (int)(sample_rate * 60.0f / 120.0f);
}

void metronome_set(Metronome *m, int bpm, int beats_per_bar, bool enabled) {
    if (bpm < 30) bpm = 30;
    if (bpm > 300) bpm = 300;
    m->bpm = bpm;
    m->beats_per_bar = (beats_per_bar < 1) ? 4 : beats_per_bar;
    m->enabled = enabled;
    m->samples_per_beat = (int)(m->sample_rate * 60.0f / (float)bpm);
}

float metronome_process(Metronome *m) {
    if (!m->enabled) return 0.0f;

    m->sample_counter++;
    if (m->sample_counter >= m->samples_per_beat) {
        m->sample_counter = 0;
        m->current_beat = (m->current_beat + 1) % m->beats_per_bar;
        // Accent downbeat (beat 0) at 1600 Hz, other beats at 800 Hz
        m->click_freq = (m->current_beat == 0) ? 1600.0f : 800.0f;
        m->click_samples_left = (int)(m->sample_rate * 0.025f); // 25ms sharp woodblock click
    }

    if (m->click_samples_left > 0) {
        float t = (float)(m->sample_rate * 0.025f - m->click_samples_left) / m->sample_rate;
        float env = (float)m->click_samples_left / (m->sample_rate * 0.025f);
        m->click_samples_left--;
        return sinf(2.0f * (float)M_PI * m->click_freq * t) * env * 0.25f;
    }
    return 0.0f;
}
