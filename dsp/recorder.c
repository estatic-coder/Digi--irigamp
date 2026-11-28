#include "recorder.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void *recorder_writer_func(void *arg) {
    AudioRecorder *rec = (AudioRecorder *)arg;
    float fbuf[2048];
    int16_t ibuf[2048];

    while (!rec->stop_thread || ringbuffer_available_read(&rec->rb) > 0) {
        uint32_t got = ringbuffer_read(&rec->rb, fbuf, 2048);
        if (got > 0 && rec->file) {
            for (uint32_t i = 0; i < got; i++) {
                float s = fbuf[i];
                if (s > 1.0f) { s = 1.0f; rec->clip_count++; }
                else if (s < -1.0f) { s = -1.0f; rec->clip_count++; }
                ibuf[i] = (int16_t)(s * 32767.0f);
            }
            fwrite(ibuf, sizeof(int16_t), got, rec->file);
            rec->total_samples += got;
        } else {
            usleep(5000);
        }
    }
    return NULL;
}

void recorder_init(AudioRecorder *rec, uint32_t sample_rate) {
    memset(rec, 0, sizeof(AudioRecorder));
    rec->sample_rate = sample_rate;
    ringbuffer_init(&rec->rb, 131072);
}

bool recorder_start(AudioRecorder *rec, const char *filepath) {
    if (rec->is_recording) recorder_stop(rec);

    rec->file = fopen(filepath, "wb");
    if (!rec->file) return false;

    strncpy(rec->filepath, filepath, sizeof(rec->filepath) - 1);
    ringbuffer_reset(&rec->rb);
    rec->total_samples = 0;
    rec->clip_count = 0;
    rec->stop_thread = false;

    uint8_t dummy[44] = {0};
    fwrite(dummy, 1, 44, rec->file);

    rec->is_recording = true;
    pthread_create(&rec->writer_thread, NULL, recorder_writer_func, rec);
    return true;
}

void recorder_write_samples(AudioRecorder *rec, const float *samples, int count) {
    if (!rec->is_recording) return;
    // Non-blocking lock-free push on real-time audio thread
    ringbuffer_write(&rec->rb, samples, (uint32_t)count);
}

void recorder_stop(AudioRecorder *rec) {
    if (!rec->is_recording) return;
    rec->is_recording = false;
    rec->stop_thread = true;

    if (rec->writer_thread) {
        pthread_join(rec->writer_thread, NULL);
        rec->writer_thread = 0;
    }

    if (rec->file) {
        uint32_t data_size = rec->total_samples * sizeof(int16_t);
        uint32_t overall_size = 36 + data_size;
        uint16_t channels = 1;
        uint16_t bits = 16;
        uint32_t byte_rate = rec->sample_rate * channels * (bits / 8);
        uint16_t block_align = channels * (bits / 8);
        uint16_t fmt = 1;

        fseek(rec->file, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, rec->file);
        fwrite(&overall_size, 4, 1, rec->file);
        fwrite("WAVEfmt ", 1, 8, rec->file);
        uint32_t sub1 = 16;
        fwrite(&sub1, 4, 1, rec->file);
        fwrite(&fmt, 2, 1, rec->file);
        fwrite(&channels, 2, 1, rec->file);
        fwrite(&rec->sample_rate, 4, 1, rec->file);
        fwrite(&byte_rate, 4, 1, rec->file);
        fwrite(&block_align, 2, 1, rec->file);
        fwrite(&bits, 2, 1, rec->file);
        fwrite("data", 1, 4, rec->file);
        fwrite(&data_size, 4, 1, rec->file);

        fclose(rec->file);
        rec->file = NULL;
        printf("Recorded: %s (%u samples, %.2f s, %d clips)\n",
               rec->filepath, rec->total_samples, (double)rec->total_samples / rec->sample_rate, rec->clip_count);
    }
}
