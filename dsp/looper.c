#include "looper.h"
#include <stdlib.h>
#include <string.h>

void looper_init(GuitarLooper *lp, float sample_rate) {
    memset(lp, 0, sizeof(GuitarLooper));
    lp->sample_rate = (sample_rate > 1000.0f) ? sample_rate : 48000.0f;
    lp->max_samples = (uint32_t)(lp->sample_rate * LOOPER_MAX_SECONDS);
    lp->loop_buf = calloc(lp->max_samples, sizeof(float));
    lp->undo_buf = calloc(lp->max_samples, sizeof(float));
    lp->state = LOOPER_EMPTY;
    lp->level = 0.85f;
}

void looper_cleanup(GuitarLooper *lp) {
    if (lp->loop_buf) { free(lp->loop_buf); lp->loop_buf = NULL; }
    if (lp->undo_buf) { free(lp->undo_buf); lp->undo_buf = NULL; }
}

void looper_trigger_rec_play_overdub(GuitarLooper *lp) {
    if (!lp->loop_buf) return;

    switch (lp->state) {
        case LOOPER_EMPTY:
            lp->loop_length = 0;
            lp->play_pos = 0;
            lp->has_undo = false;
            lp->state = LOOPER_RECORDING;
            break;

        case LOOPER_RECORDING:
            if (lp->loop_length > 256) {
                lp->play_pos = 0;
                lp->state = LOOPER_PLAYING;
            } else {
                lp->loop_length = 0;
                lp->state = LOOPER_EMPTY;
            }
            break;

        case LOOPER_PLAYING:
            if (lp->undo_buf && lp->loop_length > 0) {
                memcpy(lp->undo_buf, lp->loop_buf, lp->loop_length * sizeof(float));
                lp->has_undo = true;
            }
            lp->state = LOOPER_OVERDUBBING;
            break;

        case LOOPER_OVERDUBBING:
            lp->state = LOOPER_PLAYING;
            break;

        case LOOPER_STOPPED:
            if (lp->loop_length > 0) {
                lp->play_pos = 0;
                lp->state = LOOPER_PLAYING;
            } else {
                lp->state = LOOPER_RECORDING;
            }
            break;
    }
}

void looper_stop(GuitarLooper *lp) {
    if (lp->state == LOOPER_EMPTY) return;
    if (lp->state == LOOPER_RECORDING && lp->loop_length < 256) {
        lp->loop_length = 0;
        lp->state = LOOPER_EMPTY;
        return;
    }
    lp->play_pos = 0;
    lp->state = LOOPER_STOPPED;
}

void looper_clear(GuitarLooper *lp) {
    lp->state = LOOPER_EMPTY;
    lp->loop_length = 0;
    lp->play_pos = 0;
    lp->has_undo = false;
}

void looper_undo(GuitarLooper *lp) {
    if (!lp->has_undo || !lp->undo_buf || !lp->loop_buf || lp->loop_length == 0) return;
    LooperState prev = lp->state;
    lp->state = LOOPER_STOPPED;
    memcpy(lp->loop_buf, lp->undo_buf, lp->loop_length * sizeof(float));
    lp->has_undo = false;
    lp->state = (prev == LOOPER_OVERDUBBING || prev == LOOPER_PLAYING) ? LOOPER_PLAYING : LOOPER_STOPPED;
}

void looper_set_level(GuitarLooper *lp, float level) {
    if (level < 0.0f) level = 0.0f;
    if (level > 1.5f) level = 1.5f;
    lp->level = level;
}

float looper_process_sample(GuitarLooper *lp, float in_sample) {
    if (!lp->loop_buf) return in_sample;

    LooperState st = lp->state;
    if (st == LOOPER_EMPTY || st == LOOPER_STOPPED) {
        return in_sample;
    }

    if (st == LOOPER_RECORDING) {
        if (lp->loop_length < lp->max_samples) {
            lp->loop_buf[lp->loop_length++] = in_sample;
            lp->play_pos = lp->loop_length;
        } else {
            // Auto-wrap at max 60 seconds
            lp->play_pos = 0;
            lp->state = LOOPER_PLAYING;
        }
        return in_sample;
    }

    if (lp->loop_length == 0) return in_sample;

    uint32_t pos = lp->play_pos % lp->loop_length;
    float loop_s = lp->loop_buf[pos];

    if (st == LOOPER_OVERDUBBING) {
        float sum = loop_s + in_sample;
        if (sum > 1.2f) sum = 1.2f; else if (sum < -1.2f) sum = -1.2f;
        lp->loop_buf[pos] = sum;
    }

    lp->play_pos = (pos + 1) % lp->loop_length;
    return in_sample + loop_s * lp->level;
}

float looper_get_progress(const GuitarLooper *lp) {
    if (lp->loop_length == 0) return 0.0f;
    return (float)lp->play_pos / (float)lp->loop_length;
}

float looper_get_duration_sec(const GuitarLooper *lp) {
    return (float)lp->loop_length / lp->sample_rate;
}
