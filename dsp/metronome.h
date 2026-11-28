#ifndef METRONOME_H
#define METRONOME_H

#include <stdbool.h>

typedef struct {
    float sample_rate;
    int bpm;             // 40 to 240
    int beats_per_bar;   // 2, 3, 4, 6
    bool enabled;

    int current_beat;
    int samples_per_beat;
    int sample_counter;

    int click_samples_left;
    float click_freq;
} Metronome;

void metronome_init(Metronome *m, float sample_rate);
void metronome_set(Metronome *m, int bpm, int beats_per_bar, bool enabled);
float metronome_process(Metronome *m);

#endif // METRONOME_H
