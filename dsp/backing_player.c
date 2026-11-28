#include "backing_player.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void backing_player_init(BackingPlayer *bp, float engine_sample_rate) {
    memset(bp, 0, sizeof(BackingPlayer));
    bp->engine_sample_rate = (engine_sample_rate > 1000.0f) ? engine_sample_rate : 48000.0f;
    bp->speed = 1.0f;
    bp->gain = 0.75f;
    bp->loop_enabled = true;
    snprintf(bp->track_name, sizeof(bp->track_name), "No Backing Track Loaded");
}

void backing_player_cleanup(BackingPlayer *bp) {
    bp->playing = false;
    bp->loaded = false;
    if (bp->samples_l) { free(bp->samples_l); bp->samples_l = NULL; }
    if (bp->samples_r) { free(bp->samples_r); bp->samples_r = NULL; }
}

bool backing_player_load_wav(BackingPlayer *bp, const char *filepath) {
    FILE *f = fopen(filepath, "rb");
    if (!f) return false;

    char id[4];
    uint32_t chunk_size = 0;
    if (fread(id, 1, 4, f) != 4 || memcmp(id, "RIFF", 4) != 0) { fclose(f); return false; }
    if (fread(&chunk_size, 4, 1, f) != 1) { fclose(f); return false; }
    if (fread(id, 1, 4, f) != 4 || memcmp(id, "WAVE", 4) != 0) { fclose(f); return false; }

    uint16_t format = 1, channels = 1, bits = 16;
    uint32_t sr = 48000, data_size = 0;
    long data_offset = 0;

    while (fread(id, 1, 4, f) == 4) {
        if (fread(&chunk_size, 4, 1, f) != 1) break;
        long next_pos = ftell(f) + (long)chunk_size;
        if (memcmp(id, "fmt ", 4) == 0) {
            if (fread(&format, 2, 1, f) != 1) break;
            if (fread(&channels, 2, 1, f) != 1) break;
            if (fread(&sr, 4, 1, f) != 1) break;
            fseek(f, 6, SEEK_CUR);
            if (fread(&bits, 2, 1, f) != 1) break;
        } else if (memcmp(id, "data", 4) == 0) {
            data_size = chunk_size;
            data_offset = ftell(f);
            break;
        }
        fseek(f, next_pos, SEEK_SET);
    }

    if (data_offset == 0 || data_size == 0 || channels == 0 || (bits != 16 && bits != 24 && bits != 32)) {
        fclose(f);
        return false;
    }

    uint32_t bytes_per_sample = bits / 8;
    uint32_t frames = data_size / (bytes_per_sample * channels);
    if (frames == 0) { fclose(f); return false; }

    // Cap single track memory to ~30 minutes @ 48kHz to prevent runaway allocation
    if (frames > 90000000U) frames = 90000000U;

    float *new_l = calloc(frames, sizeof(float));
    float *new_r = calloc(frames, sizeof(float));
    if (!new_l || !new_r) {
        free(new_l);
        free(new_r);
        fclose(f);
        return false;
    }

    fseek(f, data_offset, SEEK_SET);
    for (uint32_t i = 0; i < frames; i++) {
        float ch_val[2] = {0.0f, 0.0f};
        for (uint16_t c = 0; c < channels; c++) {
            float sample = 0.0f;
            if (format == 1) {
                if (bits == 16) {
                    int16_t s;
                    if (fread(&s, 2, 1, f) == 1) sample = (float)s / 32768.0f;
                } else if (bits == 24) {
                    uint8_t b[3];
                    if (fread(b, 1, 3, f) == 3) {
                        int32_t s = ((int32_t)b[0] << 8) | ((int32_t)b[1] << 16) | ((int32_t)b[2] << 24);
                        sample = (float)s / 2147483648.0f;
                    }
                } else if (bits == 32) {
                    int32_t s;
                    if (fread(&s, 4, 1, f) == 1) sample = (float)s / 2147483648.0f;
                }
            } else if (format == 3 && bits == 32) {
                float s;
                if (fread(&s, 4, 1, f) == 1) sample = s;
            }
            if (c < 2) ch_val[c] = sample;
        }
        new_l[i] = ch_val[0];
        new_r[i] = (channels >= 2) ? ch_val[1] : ch_val[0];
    }
    fclose(f);

    bp->playing = false;
    bp->loaded = false;
    if (bp->samples_l) free(bp->samples_l);
    if (bp->samples_r) free(bp->samples_r);

    bp->samples_l = new_l;
    bp->samples_r = new_r;
    bp->total_frames = frames;
    bp->file_sample_rate = sr > 1000 ? sr : 48000;
    bp->play_pos = 0.0;
    bp->loaded = true;

    const char *slash = strrchr(filepath, '/');
    snprintf(bp->track_name, sizeof(bp->track_name), "%s", slash ? slash + 1 : filepath);
    return true;
}

void backing_player_set_playing(BackingPlayer *bp, bool playing) {
    if (!bp->loaded) { bp->playing = false; return; }
    bp->playing = playing;
}

void backing_player_seek(BackingPlayer *bp, float progress_0_to_1) {
    if (!bp->loaded || bp->total_frames == 0) return;
    if (progress_0_to_1 < 0.0f) progress_0_to_1 = 0.0f;
    if (progress_0_to_1 > 1.0f) progress_0_to_1 = 1.0f;
    bp->play_pos = (double)progress_0_to_1 * (double)(bp->total_frames - 1);
}

void backing_player_set_params(BackingPlayer *bp, float gain, float speed, bool loop_enabled) {
    if (gain < 0.0f) gain = 0.0f; else if (gain > 1.5f) gain = 1.5f;
    if (speed < 0.5f) speed = 0.5f; else if (speed > 1.5f) speed = 1.5f;
    bp->gain = gain;
    bp->speed = speed;
    bp->loop_enabled = loop_enabled;
}

void backing_player_process_sample(BackingPlayer *bp, float *out_l, float *out_r) {
    if (!bp->loaded || !bp->playing || bp->total_frames < 2) {
        *out_l = 0.0f;
        *out_r = 0.0f;
        return;
    }

    uint32_t idx0 = (uint32_t)bp->play_pos;
    if (idx0 >= bp->total_frames - 1) {
        if (bp->loop_enabled) {
            bp->play_pos = 0.0;
            idx0 = 0;
        } else {
            bp->playing = false;
            *out_l = 0.0f;
            *out_r = 0.0f;
            return;
        }
    }

    float frac = (float)(bp->play_pos - (double)idx0);
    float l = bp->samples_l[idx0] * (1.0f - frac) + bp->samples_l[idx0 + 1] * frac;
    float r = bp->samples_r[idx0] * (1.0f - frac) + bp->samples_r[idx0 + 1] * frac;

    *out_l = l * bp->gain;
    *out_r = r * bp->gain;

    double step = ((double)bp->file_sample_rate / (double)bp->engine_sample_rate) * (double)bp->speed;
    bp->play_pos += step;
}

float backing_player_get_progress(const BackingPlayer *bp) {
    if (!bp->loaded || bp->total_frames == 0) return 0.0f;
    return (float)(bp->play_pos / (double)bp->total_frames);
}

float backing_player_get_duration_sec(const BackingPlayer *bp) {
    if (!bp->loaded || bp->file_sample_rate == 0) return 0.0f;
    return (float)bp->total_frames / (float)bp->file_sample_rate;
}
