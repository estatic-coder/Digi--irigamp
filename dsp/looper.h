#ifndef LOOPER_H
#define LOOPER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LOOPER_EMPTY = 0,
    LOOPER_RECORDING,
    LOOPER_PLAYING,
    LOOPER_OVERDUBBING,
    LOOPER_STOPPED
} LooperState;

#define LOOPER_MAX_SECONDS 60

typedef struct {
    float *loop_buf;
    float *undo_buf;
    uint32_t max_samples;
    uint32_t loop_length;
    uint32_t play_pos;
    float sample_rate;
    volatile LooperState state;
    float level; // 0.0 to 1.5
    bool has_undo;
} GuitarLooper;

void looper_init(GuitarLooper *lp, float sample_rate);
void looper_cleanup(GuitarLooper *lp);

// Transport triggers (called from UI thread; safe state transitions)
void looper_trigger_rec_play_overdub(GuitarLooper *lp);
void looper_stop(GuitarLooper *lp);
void looper_clear(GuitarLooper *lp);
void looper_undo(GuitarLooper *lp);
void looper_set_level(GuitarLooper *lp, float level);

// Real-time audio callback (mono mixed in/out)
float looper_process_sample(GuitarLooper *lp, float in_sample);

// Telemetry helpers
float looper_get_progress(const GuitarLooper *lp);
float looper_get_duration_sec(const GuitarLooper *lp);

#endif // LOOPER_H
