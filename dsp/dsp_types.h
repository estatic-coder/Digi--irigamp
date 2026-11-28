#ifndef DSP_TYPES_H
#define DSP_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define MAX_AUDIO_CHANNELS 2
#define MAX_IR_LENGTH 2048
#define MAX_DELAY_SAMPLES 96000 // up to 2 seconds at 48kHz

typedef enum {
    AMP_MODEL_CLEAN = 0,
    AMP_MODEL_BLUES,
    AMP_MODEL_CRUNCH,
    AMP_MODEL_CLASSIC_OD,
    AMP_MODEL_BRITISH,
    AMP_MODEL_HIGH_GAIN,
    AMP_MODEL_MODERN_METAL,
    AMP_MODEL_COUNT
} AmpModelType;

typedef struct {
    AmpModelType model;
    int power_tube;  // 0=6L6 (Clean/Metal), 1=EL34 (British), 2=EL84 (Vox Chime), 3=6V6 (Tweed)
    float gain;      // 0.0 to 10.0
    float bass;      // 0.0 to 10.0
    float mid;       // 0.0 to 10.0
    float treble;    // 0.0 to 10.0
    float presence;  // 0.0 to 10.0
    float master;    // 0.0 to 10.0
    float volume;    // 0.0 to 10.0
    bool enabled;
} AmpParameters;

typedef enum {
    EFFECT_NOISE_GATE = 0,
    EFFECT_COMPRESSOR,
    EFFECT_WAH,
    EFFECT_OVERDRIVE,
    EFFECT_DISTORTION,
    EFFECT_FUZZ,
    EFFECT_EQUALIZER,
    EFFECT_CHORUS,
    EFFECT_FLANGER,
    EFFECT_PHASER,
    EFFECT_DELAY,
    EFFECT_REVERB,
    EFFECT_COUNT
} EffectType;

typedef struct {
    bool enabled;
    float param[8]; // Generic parameters per effect
} EffectParameters;

typedef struct {
    char name[64];
    AmpParameters amp;
    EffectParameters effects[EFFECT_COUNT];
    int effect_order[EFFECT_COUNT]; // Signal chain order
    int amp_chain_pos;              // Number of effects placed BEFORE Amp+Cab (0..EFFECT_COUNT)
    int cabinet_ir_index;
    bool cabinet_bypass;
    int mic_type;                   // Mic 1: 0=SM57, 1=R121, 2=U87, 3=MD421
    float mic_off_axis;             // 0.0 .. 1.0
    float mic_distance;             // 0.0 .. 1.0
    float mic1_level;               // 0.0 .. 1.0
    float mic1_pan;                 // -1.0 .. +1.0
    int mic2_type;                  // Mic 2: 0=SM57, 1=R121, 2=U87, 3=MD421
    float mic2_off_axis;            // 0.0 .. 1.0
    float mic2_distance;            // 0.0 .. 1.0
    float mic2_level;               // 0.0 .. 1.0
    float mic2_pan;                 // -1.0 .. +1.0
    float room_mix;                 // 0.0 .. 1.0 Studio Room Ambience
    bool feedback_guard;            // iRig TRRS crosstalk / squeal guard
    float input_gain;
    float output_master;
} Preset;

#endif // DSP_TYPES_H
