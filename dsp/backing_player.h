#ifndef BACKING_PLAYER_H
#define BACKING_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float *samples_l;
    float *samples_r;
    uint32_t total_frames;
    uint32_t file_sample_rate;
    float engine_sample_rate;

    double play_pos; // Fractional frame index (supports SpeedTrainer 0.5x..1.5x + resampling)
    bool loaded;
    volatile bool playing;
    bool loop_enabled;
    float speed;     // 0.5 to 1.5
    float gain;      // 0.0 to 1.5
    char track_name[128];
} BackingPlayer;

void backing_player_init(BackingPlayer *bp, float engine_sample_rate);
void backing_player_cleanup(BackingPlayer *bp);
bool backing_player_load_wav(BackingPlayer *bp, const char *filepath);

void backing_player_set_playing(BackingPlayer *bp, bool playing);
void backing_player_seek(BackingPlayer *bp, float progress_0_to_1);
void backing_player_set_params(BackingPlayer *bp, float gain, float speed, bool loop_enabled);

void backing_player_process_sample(BackingPlayer *bp, float *out_l, float *out_r);
float backing_player_get_progress(const BackingPlayer *bp);
float backing_player_get_duration_sec(const BackingPlayer *bp);

#endif // BACKING_PLAYER_H
