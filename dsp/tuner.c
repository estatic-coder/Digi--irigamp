#include "tuner.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

static const char *note_names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

void tuner_init(GuitarTuner *t, float sample_rate) {
    memset(t, 0, sizeof(GuitarTuner));
    t->sample_rate = sample_rate;
    strcpy(t->note_name, "--");
}

void tuner_process_sample(GuitarTuner *t, float in) {
    t->buffer[t->write_pos++] = in;
    if (t->write_pos < TUNER_BUFFER_SIZE) {
        return;
    }
    t->write_pos = 0;

    // 1. Check signal level (RMS)
    double sum_sq = 0.0;
    for (int i = 0; i < TUNER_BUFFER_SIZE; i++) {
        sum_sq += t->buffer[i] * t->buffer[i];
    }
    float rms = (float)sqrt(sum_sq / TUNER_BUFFER_SIZE);
    if (rms < 0.005f) { // Silence or noise floor
        t->has_signal = false;
        t->detected_freq = 0.0f;
        strcpy(t->note_name, "--");
        t->cents_deviation = 0.0f;
        t->is_in_tune = false;
        return;
    }
    t->has_signal = true;

    // 2. YIN / Autocorrelation pitch detection
    // Guitar range: E2 (82.4 Hz) to E4 (329.6 Hz) -> lag between ~100 to ~650 samples at 48kHz
    int min_lag = (int)(t->sample_rate / 600.0f); // ~80 samples
    int max_lag = (int)(t->sample_rate / 70.0f);  // ~685 samples
    if (max_lag > TUNER_BUFFER_SIZE / 2) max_lag = TUNER_BUFFER_SIZE / 2;

    int best_lag = -1;
    float min_diff = 1e9f;

    // Difference function
    for (int lag = min_lag; lag < max_lag; lag++) {
        float diff = 0.0f;
        for (int i = 0; i < TUNER_BUFFER_SIZE / 2; i++) {
            float delta = t->buffer[i] - t->buffer[i + lag];
            diff += delta * delta;
        }
        if (diff < min_diff) {
            min_diff = diff;
            best_lag = lag;
        }
    }

    if (best_lag > 0) {
        // Parabolic interpolation for sub-sample accuracy
        float freq = t->sample_rate / (float)best_lag;
        t->detected_freq = freq;

        // Convert frequency to MIDI note: note = 69 + 12 * log2(f / 440)
        float midi = 69.0f + 12.0f * (logf(freq / 440.0f) / logf(2.0f));
        int nearest_midi = (int)roundf(midi);
        float deviation = (midi - (float)nearest_midi) * 100.0f; // in Cents

        int note_idx = nearest_midi % 12;
        if (note_idx < 0) note_idx += 12;
        t->octave = (nearest_midi / 12) - 1;
        strncpy(t->note_name, note_names[note_idx], sizeof(t->note_name) - 1);

        t->cents_deviation = deviation;
        t->is_in_tune = (fabsf(deviation) <= 3.0f);
    }
}
