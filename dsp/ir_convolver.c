#include "ir_convolver.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static void configure_mic_channel(CabMicChannel *mic, float sr, int type, float off_axis, float distance, float level, float pan) {
    if (type < 0 || type > 3) type = 0;
    if (off_axis < 0.0f) off_axis = 0.0f; else if (off_axis > 1.0f) off_axis = 1.0f;
    if (distance < 0.0f) distance = 0.0f; else if (distance > 1.0f) distance = 1.0f;
    if (level < 0.0f) level = 0.0f; else if (level > 1.0f) level = 1.0f;
    if (pan < -1.0f) pan = -1.0f; else if (pan > 1.0f) pan = 1.0f;

    mic->type = type;
    mic->off_axis = off_axis;
    mic->distance = distance;
    mic->level = level;
    mic->pan = pan;

    if (type == 0) {
        // Shure SM57 Dynamic: upper-mid bite
        biquad_configure(&mic->voicing_eq, BIQUAD_PEAK, 2800.0f, sr, 1.1f, 2.5f);
    } else if (type == 1) {
        // Royer R121 Ribbon: dark warm smooth top
        biquad_configure(&mic->voicing_eq, BIQUAD_HIGHSHELF, 3200.0f, sr, 0.707f, -3.5f);
    } else if (type == 2) {
        // Neumann U87 Condenser: airy wide detail
        biquad_configure(&mic->voicing_eq, BIQUAD_HIGHSHELF, 4800.0f, sr, 0.707f, 2.0f);
    } else {
        // Sennheiser MD421 Dynamic: tight low-mid punch
        biquad_configure(&mic->voicing_eq, BIQUAD_PEAK, 900.0f, sr, 1.0f, 2.2f);
    }

    float prox_db = (1.0f - distance) * 3.0f;
    biquad_configure(&mic->proximity_eq, BIQUAD_LOWSHELF, 120.0f, sr, 0.707f, prox_db);

    float cut_hz = 6800.0f - off_axis * 4200.0f;
    biquad_configure(&mic->axis_lpf, BIQUAD_LOWPASS, cut_hz, sr, 0.707f, 0.0f);
}

void ir_convolver_init(IRConvolver *conv) {
    memset(conv, 0, sizeof(IRConvolver));
    conv->bypass = false;
    conv->ir_data = calloc(MAX_IR_LENGTH, sizeof(float));
    conv->ir_length = 0;
    conv->sample_rate = 48000.0f;
    strncpy(conv->current_name, "Bypass", sizeof(conv->current_name) - 1);
    ir_convolver_set_dual_mics(conv, 0, 0.25f, 0.2f, 0.85f, -0.15f, 1, 0.55f, 0.35f, 0.45f, 0.2f, 0.18f);
}

void ir_convolver_set_sample_rate(IRConvolver *conv, float sample_rate) {
    conv->sample_rate = (sample_rate > 1000.0f) ? sample_rate : 48000.0f;
    ir_convolver_set_dual_mics(conv,
        conv->mic1.type, conv->mic1.off_axis, conv->mic1.distance, conv->mic1.level, conv->mic1.pan,
        conv->mic2.type, conv->mic2.off_axis, conv->mic2.distance, conv->mic2.level, conv->mic2.pan,
        conv->room_mix);
}

void ir_convolver_set_dual_mics(IRConvolver *conv,
                                int m1_type, float m1_axis, float m1_dist, float m1_lvl, float m1_pan,
                                int m2_type, float m2_axis, float m2_dist, float m2_lvl, float m2_pan,
                                float room_mix) {
    if (room_mix < 0.0f) room_mix = 0.0f; else if (room_mix > 1.0f) room_mix = 1.0f;
    conv->room_mix = room_mix;
    float sr = conv->sample_rate > 1000.0f ? conv->sample_rate : 48000.0f;
    configure_mic_channel(&conv->mic1, sr, m1_type, m1_axis, m1_dist, m1_lvl, m1_pan);
    configure_mic_channel(&conv->mic2, sr, m2_type, m2_axis, m2_dist, m2_lvl, m2_pan);
}

void ir_convolver_set_mic_room(IRConvolver *conv, int mic_type, float off_axis, float distance, float room_mix) {
    ir_convolver_set_dual_mics(conv, mic_type, off_axis, distance, conv->mic1.level, conv->mic1.pan,
                               conv->mic2.type, conv->mic2.off_axis, conv->mic2.distance, conv->mic2.level, conv->mic2.pan,
                               room_mix);
}

void ir_convolver_cleanup(IRConvolver *conv) {
    if (conv->ir_data) {
        free(conv->ir_data);
        conv->ir_data = NULL;
    }
}

void ir_convolver_set_bypass(IRConvolver *conv, bool bypass) {
    conv->bypass = bypass;
}

bool ir_convolver_load_wav(IRConvolver *conv, const char *filepath) {
    FILE *f = fopen(filepath, "rb");
    if (!f) {
        printf("Failed to open IR file: %s\n", filepath);
        return false;
    }

    char id[4];
    uint32_t chunk_size;
    fread(id, 1, 4, f);
    if (memcmp(id, "RIFF", 4) != 0) { fclose(f); return false; }
    fread(&chunk_size, 4, 1, f);
    fread(id, 1, 4, f);
    if (memcmp(id, "WAVE", 4) != 0) { fclose(f); return false; }

    uint16_t format = 1, channels = 1, bits_per_sample = 16;
    uint32_t sample_rate = 48000, data_size = 0;
    long data_offset = 0;

    while (fread(id, 1, 4, f) == 4) {
        fread(&chunk_size, 4, 1, f);
        long next_pos = ftell(f) + chunk_size;
        if (memcmp(id, "fmt ", 4) == 0) {
            fread(&format, 2, 1, f);
            fread(&channels, 2, 1, f);
            fread(&sample_rate, 4, 1, f);
            fseek(f, 6, SEEK_CUR); // byte_rate, block_align
            fread(&bits_per_sample, 2, 1, f);
        } else if (memcmp(id, "data", 4) == 0) {
            data_size = chunk_size;
            data_offset = ftell(f);
            break;
        }
        fseek(f, next_pos, SEEK_SET);
    }

    if (data_offset == 0 || data_size == 0) {
        fclose(f);
        return false;
    }

    fseek(f, data_offset, SEEK_SET);
    int bytes_per_sample = bits_per_sample / 8;
    int total_samples = data_size / bytes_per_sample;
    int total_frames = total_samples / channels;
    int frames_to_load = (total_frames > MAX_IR_LENGTH) ? MAX_IR_LENGTH : total_frames;

    conv->ir_length = frames_to_load;

    for (int i = 0; i < frames_to_load; i++) {
        float sample = 0.0f;
        for (int ch = 0; ch < channels; ch++) {
            if (format == 1) { // PCM integer
                if (bits_per_sample == 16) {
                    int16_t s;
                    if (fread(&s, 2, 1, f) == 1) sample += (float)s / 32768.0f;
                } else if (bits_per_sample == 24) {
                    uint8_t b[3];
                    if (fread(b, 1, 3, f) == 3) {
                        int32_t s = (b[0] << 8) | (b[1] << 16) | (b[2] << 24);
                        sample += (float)s / 2147483648.0f;
                    }
                } else if (bits_per_sample == 32) {
                    int32_t s;
                    if (fread(&s, 4, 1, f) == 1) sample += (float)s / 2147483648.0f;
                }
            } else if (format == 3) { // IEEE float
                float s;
                if (fread(&s, 4, 1, f) == 1) sample += s;
            }
        }
        sample /= channels;
        conv->ir_data[i] = sample;
    }
    fclose(f);

    // Normalize FIR filter coefficients by RMS energy (L2) so real cabinet IRs don't suffer ~22 dB L1 insertion loss
    double sum_sq = 0.0;
    for (int i = 0; i < frames_to_load; i++) {
        sum_sq += (double)conv->ir_data[i] * conv->ir_data[i];
    }
    if (sum_sq > 1e-9) {
        float rms_norm = 0.50f / (float)sqrt(sum_sq);
        for (int i = 0; i < frames_to_load; i++) {
            conv->ir_data[i] *= rms_norm;
        }
    }

    // Extract filename for display
    const char *slash = strrchr(filepath, '/');
    strncpy(conv->current_name, slash ? slash + 1 : filepath, sizeof(conv->current_name) - 1);
    printf("Loaded IR: %s (%d frames, %d Hz, %d bits)\n", conv->current_name, conv->ir_length, sample_rate, bits_per_sample);
    return true;
}

static inline float process_mic_channel(CabMicChannel *m, float raw_cab) {
    float s = biquad_process(&m->voicing_eq, raw_cab);
    s = biquad_process(&m->proximity_eq, s);
    s = biquad_process(&m->axis_lpf, s);
    return s * m->level;
}

float ir_convolver_process(IRConvolver *conv, float in) {
    if (conv->bypass || conv->ir_length == 0) {
        return in;
    }

    conv->history[conv->history_pos] = in;
    float sum = 0.0f;
    int len = conv->ir_length;
    int pos = conv->history_pos;

    for (int k = 0; k < len; k++) {
        int idx = pos - k;
        if (idx < 0) idx += MAX_IR_LENGTH;
        sum += conv->history[idx] * conv->ir_data[k];
    }
    conv->history_pos = (conv->history_pos + 1) % MAX_IR_LENGTH;

    float m1 = process_mic_channel(&conv->mic1, sum);
    float m2 = process_mic_channel(&conv->mic2, sum);
    float total_lvl = conv->mic1.level + conv->mic2.level;
    float norm = (total_lvl > 1.0f) ? (1.0f / total_lvl) : 1.0f;
    return (m1 + m2) * norm;
}

void ir_convolver_process_stereo(IRConvolver *conv, float in, float *out_l, float *out_r) {
    if (conv->bypass || conv->ir_length == 0) {
        *out_l = in;
        *out_r = in;
        return;
    }

    conv->history[conv->history_pos] = in;
    float sum = 0.0f;
    int len = conv->ir_length;
    int pos = conv->history_pos;
    for (int k = 0; k < len; k++) {
        int idx = pos - k;
        if (idx < 0) idx += MAX_IR_LENGTH;
        sum += conv->history[idx] * conv->ir_data[k];
    }
    conv->history_pos = (conv->history_pos + 1) % MAX_IR_LENGTH;

    float m1 = process_mic_channel(&conv->mic1, sum);
    float m2 = process_mic_channel(&conv->mic2, sum);
    float total_lvl = conv->mic1.level + conv->mic2.level;
    float norm = (total_lvl > 1.0f) ? (1.0f / total_lvl) : 1.0f;

    float m1_l = m1 * (0.5f * (1.0f - conv->mic1.pan));
    float m1_r = m1 * (0.5f * (1.0f + conv->mic1.pan));
    float m2_l = m2 * (0.5f * (1.0f - conv->mic2.pan));
    float m2_r = m2 * (0.5f * (1.0f + conv->mic2.pan));

    // Compensate constant-sum pan (+3 dB center -> unity)
    float cab_l = (m1_l + m2_l) * 1.4f * norm;
    float cab_r = (m1_r + m2_r) * 1.4f * norm;
    float cab_mono = 0.5f * (cab_l + cab_r);

    if (conv->room_mix <= 0.005f) {
        *out_l = cab_l;
        *out_r = cab_r;
        return;
    }

    float sr = conv->sample_rate > 1000.0f ? conv->sample_rate : 48000.0f;
    int d_l = (int)(0.013f * sr);
    int d_r = (int)(0.019f * sr);
    if (d_l >= CAB_ROOM_BUF_SIZE) d_l = CAB_ROOM_BUF_SIZE - 1;
    if (d_r >= CAB_ROOM_BUF_SIZE) d_r = CAB_ROOM_BUF_SIZE - 1;

    int idx_l = (conv->room_pos - d_l + CAB_ROOM_BUF_SIZE) % CAB_ROOM_BUF_SIZE;
    int idx_r = (conv->room_pos - d_r + CAB_ROOM_BUF_SIZE) % CAB_ROOM_BUF_SIZE;

    float ref_l = conv->room_buf_l[idx_l];
    float ref_r = conv->room_buf_r[idx_r];

    conv->room_buf_l[conv->room_pos] = cab_mono + ref_r * 0.28f;
    conv->room_buf_r[conv->room_pos] = cab_mono + ref_l * 0.25f;
    conv->room_pos = (conv->room_pos + 1) % CAB_ROOM_BUF_SIZE;

    float wet = conv->room_mix * 0.45f;
    *out_l = cab_l * (1.0f - wet * 0.35f) + ref_l * wet;
    *out_r = cab_r * (1.0f - wet * 0.35f) + ref_r * wet;
}

// Generate authentic cabinet impulse response WAV files
void generate_bundled_irs(const char *output_dir, float sample_rate) {
    typedef struct {
        const char *filename;
        float f_res;    // Cabinet primary resonance (Hz)
        float q_res;    // Resonance Q
        float f_mid;    // Mid peak frequency (Hz)
        float mid_gain; // Mid peak gain dB
        float f_high;   // High cut frequency (Hz)
        float decay;    // Room reflection decay
    } CabProfile;

    CabProfile profiles[5] = {
        {"4x12_vintage30_sm57.wav",    95.0f, 2.5f, 2400.0f, +5.0f, 5500.0f, 40.0f},
        {"4x12_greenback_r121.wav",    85.0f, 2.0f, 1800.0f, +2.5f, 4600.0f, 35.0f},
        {"2x12_ac30_alnico_blue.wav", 105.0f, 2.8f, 3200.0f, +4.5f, 6200.0f, 45.0f},
        {"1x12_deluxe_clean.wav",      90.0f, 1.8f, 2200.0f, -1.0f, 6500.0f, 30.0f},
        {"4x12_recto_modern_metal.wav", 78.0f, 3.2f, 3600.0f, +6.0f, 5800.0f, 50.0f}
    };

    int ir_frames = 1024; // ~21.3 ms at 48kHz
    float *buffer = calloc(ir_frames, sizeof(float));

    for (int p = 0; p < 5; p++) {
        memset(buffer, 0, ir_frames * sizeof(float));
        CabProfile *cp = &profiles[p];

        for (int i = 0; i < ir_frames; i++) {
            float t = (float)i / sample_rate;
            float env = expf(-cp->decay * t);

            // Cabinet body resonance + speaker cone breakups
            float s = 1.0f * sinf(2.0f * M_PI * cp->f_res * t)
                    + 0.5f * sinf(2.0f * M_PI * (cp->f_res * 1.8f) * t)
                    + (cp->mid_gain > 0 ? 0.7f : 0.3f) * sinf(2.0f * M_PI * cp->f_mid * t)
                    + 0.3f * sinf(2.0f * M_PI * (cp->f_mid * 1.4f) * t);

            // High frequency roll-off and reflections
            if (t > 0.002f) {
                s += 0.15f * sinf(2.0f * M_PI * 450.0f * (t - 0.002f)) * expf(-25.0f * t);
            }
            buffer[i] = (i == 0 ? 0.9f : s * env);
        }

        char path[256];
        snprintf(path, sizeof(path), "%s/%s", output_dir, cp->filename);

        FILE *f = fopen(path, "wb");
        if (f) {
            uint32_t data_size = ir_frames * sizeof(int16_t);
            uint32_t file_size = 36 + data_size;
            uint16_t fmt = 1, channels = 1, bits = 16;
            uint32_t rate = (uint32_t)sample_rate;
            uint32_t byte_rate = rate * channels * (bits / 8);
            uint16_t align = channels * (bits / 8);

            fwrite("RIFF", 1, 4, f);
            fwrite(&file_size, 4, 1, f);
            fwrite("WAVEfmt ", 1, 8, f);
            uint32_t sub1 = 16;
            fwrite(&sub1, 4, 1, f);
            fwrite(&fmt, 2, 1, f);
            fwrite(&channels, 2, 1, f);
            fwrite(&rate, 4, 1, f);
            fwrite(&byte_rate, 4, 1, f);
            fwrite(&align, 2, 1, f);
            fwrite(&bits, 2, 1, f);
            fwrite("data", 1, 4, f);
            fwrite(&data_size, 4, 1, f);

            for (int i = 0; i < ir_frames; i++) {
                int16_t samp = (int16_t)(buffer[i] * 28000.0f);
                fwrite(&samp, 2, 1, f);
            }
            fclose(f);
            printf("Generated bundled IR: %s\n", path);
        }
    }
    free(buffer);
}
