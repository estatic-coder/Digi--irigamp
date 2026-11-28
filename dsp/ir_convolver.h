#ifndef IR_CONVOLVER_H
#define IR_CONVOLVER_H

#include "dsp_types.h"
#include "biquad.h"

#define CAB_ROOM_BUF_SIZE 2048

typedef struct {
    int type;       // 0=SM57, 1=R121, 2=U87, 3=MD421
    float off_axis; // 0..1
    float distance; // 0..1
    float level;    // 0..1
    float pan;      // -1..+1
    Biquad voicing_eq;
    Biquad proximity_eq;
    Biquad axis_lpf;
} CabMicChannel;

typedef struct {
    float *ir_data;
    int ir_length;
    float history[MAX_IR_LENGTH];
    int history_pos;
    bool bypass;
    char current_name[128];

    // IK Multimedia AmpliTube Dual-Mic Cab Room + Stereo Ambience
    float sample_rate;
    CabMicChannel mic1;
    CabMicChannel mic2;
    float room_mix; // 0..1

    float room_buf_l[CAB_ROOM_BUF_SIZE];
    float room_buf_r[CAB_ROOM_BUF_SIZE];
    int room_pos;
} IRConvolver;

void ir_convolver_init(IRConvolver *conv);
void ir_convolver_set_sample_rate(IRConvolver *conv, float sample_rate);
void ir_convolver_cleanup(IRConvolver *conv);
bool ir_convolver_load_wav(IRConvolver *conv, const char *filepath);
void ir_convolver_set_bypass(IRConvolver *conv, bool bypass);

void ir_convolver_set_mic_room(IRConvolver *conv, int mic_type, float off_axis, float distance, float room_mix);
void ir_convolver_set_dual_mics(IRConvolver *conv,
                                int m1_type, float m1_axis, float m1_dist, float m1_lvl, float m1_pan,
                                int m2_type, float m2_axis, float m2_dist, float m2_lvl, float m2_pan,
                                float room_mix);

float ir_convolver_process(IRConvolver *conv, float in);
void ir_convolver_process_stereo(IRConvolver *conv, float in, float *out_l, float *out_r);

void generate_bundled_irs(const char *output_dir, float sample_rate);

#endif // IR_CONVOLVER_H
