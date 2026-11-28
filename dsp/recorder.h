#ifndef RECORDER_H
#define RECORDER_H

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <pthread.h>
#include "../audio_backend/audio_ringbuffer.h"

typedef struct {
    FILE *file;
    char filepath[256];
    volatile bool is_recording;
    volatile bool stop_thread;
    uint32_t sample_rate;
    uint32_t total_samples;
    int clip_count;
    AudioRingBuffer rb;
    pthread_t writer_thread;
} AudioRecorder;

void recorder_init(AudioRecorder *rec, uint32_t sample_rate);
bool recorder_start(AudioRecorder *rec, const char *filepath);
void recorder_write_samples(AudioRecorder *rec, const float *samples, int count);
void recorder_stop(AudioRecorder *rec);

#endif // RECORDER_H
