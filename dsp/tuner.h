#ifndef TUNER_H
#define TUNER_H

#include <stdbool.h>

#define TUNER_BUFFER_SIZE 2048

typedef struct {
    float sample_rate;
    float buffer[TUNER_BUFFER_SIZE];
    int write_pos;

    float detected_freq;
    char note_name[4];
    int octave;
    float cents_deviation; // -50 to +50 cents
    bool is_in_tune;       // Within +/- 3 cents
    bool has_signal;
} GuitarTuner;

void tuner_init(GuitarTuner *t, float sample_rate);
void tuner_process_sample(GuitarTuner *t, float in);

#endif // TUNER_H
