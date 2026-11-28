#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <time.h>
#include <alsa/asoundlib.h>

#define RATE 48000
#define CHANNELS 2
#define DEFAULT_PERIOD 128

typedef struct {
    char riff[4];
    uint32_t overall_size;
    char wave[4];
    char fmt_chunk_marker[4];
    uint32_t length_of_fmt;
    uint16_t format_type;
    uint16_t channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    char data_chunk_header[4];
    uint32_t data_size;
} WavHeader;

void write_wav(const char *filename, const short *data, int frames, int rate, int channels) {
    FILE *f = fopen(filename, "wb");
    if (!f) {
        printf("Error writing to %s\n", filename);
        return;
    }
    WavHeader h;
    memcpy(h.riff, "RIFF", 4);
    h.overall_size = sizeof(WavHeader) - 8 + frames * channels * sizeof(short);
    memcpy(h.wave, "WAVE", 4);
    memcpy(h.fmt_chunk_marker, "fmt ", 4);
    h.length_of_fmt = 16;
    h.format_type = 1;
    h.channels = channels;
    h.sample_rate = rate;
    h.bits_per_sample = 16;
    h.byte_rate = rate * channels * sizeof(short);
    h.block_align = channels * sizeof(short);
    memcpy(h.data_chunk_header, "data", 4);
    h.data_size = frames * channels * sizeof(short);
    fwrite(&h, sizeof(h), 1, f);
    fwrite(data, sizeof(short), frames * channels, f);
    fclose(f);
    printf("Saved WAV to: %s (%d frames, %.2f seconds)\n", filename, frames, (double)frames / rate);
}

// Inspect and configure ALSA controls
int configure_alsa_mixer(const char *card, int set_clean) {
    snd_ctl_t *ctl;
    snd_ctl_elem_id_t *id;
    snd_ctl_elem_value_t *val;
    int err;

    if ((err = snd_ctl_open(&ctl, card, 0)) < 0) {
        printf("Cannot open card control %s: %s\n", card, snd_strerror(err));
        return -1;
    }

    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_value_alloca(&val);

    printf("\n--- ALSA Hardware Status on %s ---\n", card);

    // Check Headphone Jack
    snd_ctl_elem_id_set_name(id, "Headphone Jack");
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) >= 0) {
        int plugged = snd_ctl_elem_value_get_boolean(val, 0);
        printf("  3.5mm Headphone / Headset Jack: %s\n", plugged ? "PLUGGED IN [CONNECTED]" : "UNPLUGGED [DISCONNECTED]");
        if (!plugged) {
            printf("  [!] Notice: When unplugged, capture uses internal laptop mic.\n");
            printf("      Plug the iRig into the 3.5mm jack to route audio to headset mic!\n");
        }
    }

    // Check & optionally configure Mic Boost
    snd_ctl_elem_id_set_name(id, "Mic Boost Volume");
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) >= 0) {
        long cur = snd_ctl_elem_value_get_integer(val, 0);
        printf("  Mic Boost Volume: %ld (0=0dB, 1=+10dB, 2=+20dB, 3=+30dB)\n", cur);
        if (set_clean && cur > 0) {
            printf("  -> Locking Mic Boost to 0 to prevent analog pre-amp distortion on guitar signals...\n");
            snd_ctl_elem_value_set_integer(val, 0, 0);
            snd_ctl_elem_value_set_integer(val, 1, 0);
            snd_ctl_elem_write(ctl, val);
        }
    }

    // Check Capture Volume
    snd_ctl_elem_id_set_name(id, "Capture Volume");
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) >= 0) {
        long cur0 = snd_ctl_elem_value_get_integer(val, 0);
        long cur1 = snd_ctl_elem_value_get_integer(val, 1);
        printf("  Capture Volume: Left=%ld, Right=%ld (range 0..63)\n", cur0, cur1);
        if (set_clean && cur0 > 50) {
            printf("  -> Setting Capture Volume to clean nominal level (40/63) to prevent clipping...\n");
            snd_ctl_elem_value_set_integer(val, 0, 40);
            snd_ctl_elem_value_set_integer(val, 1, 40);
            snd_ctl_elem_write(ctl, val);
        }
    }

    snd_ctl_close(ctl);
    printf("------------------------------------\n\n");
    return 0;
}

void print_meter(double peak_db, double rms_db, int is_clipping) {
    int bar_width = 40;
    // Map -60 dB to 0 dB to 0..bar_width
    int peak_pos = (int)((peak_db + 60.0) / 60.0 * bar_width);
    if (peak_pos < 0) peak_pos = 0;
    if (peak_pos > bar_width) peak_pos = bar_width;

    int rms_pos = (int)((rms_db + 60.0) / 60.0 * bar_width);
    if (rms_pos < 0) rms_pos = 0;
    if (rms_pos > bar_width) rms_pos = bar_width;

    char bar[50];
    for (int i = 0; i < bar_width; i++) {
        if (i < rms_pos) {
            if (i > bar_width * 0.85) bar[i] = '#'; // Red zone
            else if (i > bar_width * 0.65) bar[i] = '='; // Yellow zone
            else bar[i] = '-'; // Green zone
        } else if (i == peak_pos) {
            bar[i] = '|';
        } else {
            bar[i] = ' ';
        }
    }
    bar[bar_width] = '\0';

    printf("\r[%s] Peak: %6.1f dBFS | RMS: %6.1f dBFS %s",
           bar, peak_db, rms_db, is_clipping ? "[CLIP!]" : "       ");
    fflush(stdout);
}

int run_monitor(const char *dev, int duration_sec, const char *record_path) {
    snd_pcm_t *cap;
    snd_pcm_hw_params_t *params;
    int err;

    if ((err = snd_pcm_open(&cap, dev, SND_PCM_STREAM_CAPTURE, 0)) < 0) {
        printf("Error opening capture device %s: %s\n", dev, snd_strerror(err));
        return 1;
    }

    snd_pcm_hw_params_alloca(&params);
    snd_pcm_hw_params_any(cap, params);
    snd_pcm_hw_params_set_access(cap, params, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(cap, params, SND_PCM_FORMAT_S16_LE);
    snd_pcm_hw_params_set_channels(cap, params, CHANNELS);
    unsigned int r = RATE;
    snd_pcm_hw_params_set_rate_near(cap, params, &r, 0);
    snd_pcm_uframes_t p = DEFAULT_PERIOD;
    snd_pcm_hw_params_set_period_size_near(cap, params, &p, 0);
    snd_pcm_uframes_t buf = p * 4;
    snd_pcm_hw_params_set_buffer_size_near(cap, params, &buf);

    if ((err = snd_pcm_hw_params(cap, params)) < 0) {
        printf("Error setting params: %s\n", snd_strerror(err));
        snd_pcm_close(cap);
        return 1;
    }
    snd_pcm_prepare(cap);

    printf("Starting live signal meter on %s (%d sec)...\n", dev, duration_sec);
    printf("Legend: Green [-], Amber [=], Red [#], Peak [|]\n");

    short *buffer = malloc(p * CHANNELS * sizeof(short));
    short *recorded = NULL;
    int total_frames = r * duration_sec;
    if (record_path) {
        recorded = malloc(total_frames * CHANNELS * sizeof(short));
    }

    int captured = 0;
    int clip_count = 0;
    double max_peak = 0;
    double sum_rms = 0;
    double sum_dc = 0;
    int meter_blocks = 0;

    while (captured < total_frames) {
        int r_frames = snd_pcm_readi(cap, buffer, p);
        if (r_frames < 0) {
            snd_pcm_recover(cap, r_frames, 0);
            continue;
        }

        if (recorded) {
            memcpy(recorded + captured * CHANNELS, buffer, r_frames * CHANNELS * sizeof(short));
        }
        captured += r_frames;

        // Meter calculations on left channel (mono guitar input)
        double block_sq = 0;
        double block_sum = 0;
        short block_peak = 0;
        for (int i = 0; i < r_frames; i++) {
            short s = buffer[i * CHANNELS]; // guitar is on Left/Mono
            short abs_s = abs(s);
            if (abs_s > block_peak) block_peak = abs_s;
            block_sum += (double)s;
            block_sq += (double)s * s;
        }

        double mean = block_sum / r_frames;
        double ac_sq = block_sq - (block_sum * block_sum) / r_frames;
        if (ac_sq < 0.0) ac_sq = 0.0;
        double rms = sqrt(ac_sq / r_frames);
        double peak_db = 20.0 * log10((block_peak + 1e-9) / 32768.0);
        double rms_db = 20.0 * log10((rms + 1e-9) / 32768.0);

        int is_clipping = (block_peak >= 32760);
        if (is_clipping) clip_count++;
        if (block_peak > max_peak) max_peak = block_peak;
        sum_rms += rms;
        sum_dc += mean / 32768.0;
        meter_blocks++;

        // Update meter every ~40 ms (approx every 15 blocks of 128)
        if (meter_blocks % 15 == 0) {
            print_meter(peak_db, rms_db, is_clipping);
        }
    }
    printf("\n\n=== Session Summary ===\n");
    printf("Total Frames Captured: %d (%.2f s)\n", captured, (double)captured / r);
    double overall_max_db = 20.0 * log10((max_peak + 1e-9) / 32768.0);
    double avg_rms = sum_rms / (meter_blocks ? meter_blocks : 1);
    double avg_rms_db = 20.0 * log10((avg_rms + 1e-9) / 32768.0);
    double avg_dc = sum_dc / (meter_blocks ? meter_blocks : 1);
    printf("Peak Level:    %.2f dBFS\n", overall_max_db);
    printf("Average RMS:   %.2f dBFS\n", avg_rms_db);
    printf("Raw DC Bias:   %+.5f FSR\n", avg_dc);
    printf("Signal Status: %s\n", overall_max_db > -50.0 ? "SIGNAL PRESENT" : "QUIET / NO GUITAR SIGNAL");
    printf("Clipping Evts: %d\n", clip_count);

    if (record_path && recorded) {
        write_wav(record_path, recorded, captured, r, CHANNELS);
        free(recorded);
    }

    snd_pcm_close(cap);
    free(buffer);
    return 0;
}

int main(int argc, char **argv) {
    const char *card = "hw:1";
    const char *pcm_dev = "hw:1,0";
    int duration = 5;
    const char *wav_out = "/home/zeraphynx/Projects/guitar_amp_project/docs/test_capture.wav";

    if (argc > 1) duration = atoi(argv[1]);
    if (argc > 2) wav_out = argv[2];
    if (argc > 3) pcm_dev = argv[3];

    printf("====================================================\n");
    printf("   ORIGINAL ANALOG iRIG HARDWARE & SIGNAL DIAGNOSTICS\n");
    printf("====================================================\n");
    printf("Capture Endpoint: %s | Duration: %d seconds\n", pcm_dev, duration);

    configure_alsa_mixer(card, 1);

    run_monitor(pcm_dev, duration, wav_out);

    return 0;
}
