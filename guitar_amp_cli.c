#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include "engine/guitar_engine.h"
#include "engine/preset_manager.h"
#include "audio_backend/audio_io.h"

static volatile bool keep_running = true;

static void int_handler(int dummy) {
    (void)dummy;
    keep_running = false;
}

static void on_audio_process(const float *in, float *out_l, float *out_r, int frames, void *user_data) {
    guitar_engine_process_block((GuitarEngine *)user_data, in, out_l, out_r, frames);
}

int main(int argc, char **argv) {
    signal(SIGINT, int_handler);

    printf("===================================================================\n");
    printf("   ORIGINAL ANALOG iRIG GUITAR AMPLIFIER SYSTEM (CLI & ENGINE)     \n");
    printf("   Arch Linux - PipeWire Native + ALSA Direct - Sub-10ms DSP       \n");
    printf("===================================================================\n\n");

    float sample_rate = 48000.0f;
    int buffer_size = 128;

    const char *ir_files[5] = {
        "/home/zeraphynx/Projects/guitar_amp_project/ir_profiles/4x12_vintage30_sm57.wav",
        "/home/zeraphynx/Projects/guitar_amp_project/ir_profiles/4x12_greenback_r121.wav",
        "/home/zeraphynx/Projects/guitar_amp_project/ir_profiles/2x12_ac30_alnico_blue.wav",
        "/home/zeraphynx/Projects/guitar_amp_project/ir_profiles/1x12_deluxe_clean.wav",
        "/home/zeraphynx/Projects/guitar_amp_project/ir_profiles/4x12_recto_modern_metal.wav"
    };

    generate_bundled_irs("/home/zeraphynx/Projects/guitar_amp_project/ir_profiles", sample_rate);

    AudioConfig config = {
        .backend_type = BACKEND_PIPEWIRE,
        .input_device = "default",
        .output_device = "default",
        .sample_rate = (uint32_t)sample_rate,
        .buffer_size = buffer_size,
        .use_test_file = false
    };

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--list-devices") == 0) {
            audio_backend_list_devices();
            return 0;
        } else if (strcmp(argv[i], "--test-file") == 0 && i + 1 < argc) {
            config.use_test_file = true;
            strncpy(config.test_file_path, argv[++i], sizeof(config.test_file_path) - 1);
        } else if (strcmp(argv[i], "--backend") == 0 && i + 1 < argc) {
            const char *b = argv[++i];
            config.backend_type = (strcmp(b, "alsa") == 0) ? BACKEND_ALSA_DIRECT : BACKEND_PIPEWIRE;
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            strncpy(config.input_device, argv[++i], sizeof(config.input_device) - 1);
            if (strncmp(config.input_device, "hw:", 3) == 0) config.backend_type = BACKEND_ALSA_DIRECT;
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            strncpy(config.output_device, argv[++i], sizeof(config.output_device) - 1);
        } else if (strcmp(argv[i], "--buffer") == 0 && i + 1 < argc) {
            config.buffer_size = atoi(argv[++i]);
        }
    }

    HardwareAudioDiagnostics diag;
    audio_inspect_hardware_jack(&diag);
    printf("[Hardware Diagnostics] %s\n", diag.status_message);

    // Automatically target Ryzen ALC294 analog input node in PipeWire if available and input="default"
    if (!config.use_test_file && config.backend_type == BACKEND_PIPEWIRE &&
        strcmp(config.input_device, "default") == 0) {
        AudioEndpointInfo eps[MAX_ENDPOINTS];
        int n = audio_enumerate_endpoints(eps, MAX_ENDPOINTS);
        for (int i = 0; i < n; i++) {
            if (eps[i].is_input && eps[i].is_pipewire && eps[i].is_audio_jack) {
                strncpy(config.input_device, eps[i].id, sizeof(config.input_device) - 1);
                break;
            }
        }
    }

    GuitarEngine eng;
    guitar_engine_init(&eng, sample_rate, config.buffer_size);

    PresetManager pm;
    preset_manager_init(&pm);
    const Preset *init_p = preset_manager_get_current(&pm);
    if (init_p) {
        guitar_engine_load_preset(&eng, init_p, ir_files[init_p->cabinet_ir_index]);
    }

    AudioBackend *ab = audio_backend_create(&config, on_audio_process, &eng);
    if (!audio_backend_start(ab)) {
        printf("Failed to start audio backend: %s\n", audio_backend_get_last_error(ab));
        guitar_engine_cleanup(&eng);
        return 1;
    }

    printf("\n>>> Amp LIVE (%s | In: %s | Out: %s | Nominal Buffer: %.2f ms) <<<\n",
           config.backend_type == BACKEND_PIPEWIRE ? "PipeWire Native" : "ALSA Direct",
           config.use_test_file ? config.test_file_path : config.input_device,
           config.output_device,
           audio_backend_get_theoretical_latency_ms(ab));
    printf("Controls: 1..8 Presets | t Tuner | m Metronome | r Record | c Cab Bypass | q Quit\n\n");

    int loop_counter = 0;
    int max_cycles = (config.use_test_file ? 30 : 1000000);
    while (keep_running && loop_counter < max_cycles) {
        usleep(100000);
        loop_counter++;
        printf("\r[METERS] In: %5.1f dBFS %s | Out: %5.1f dBFS %s | Preset: [%s] | XRUNs: %d   ",
               eng.in_peak_db, eng.in_clipping ? "[CLIP]" : "      ",
               eng.out_peak_db, eng.out_clipping ? "[CLIP]" : "      ",
               eng.current_preset.name,
               audio_backend_get_xrun_count(ab));
        fflush(stdout);
    }

    printf("\nShutting down...\n");
    audio_backend_destroy(ab);
    guitar_engine_cleanup(&eng);
    return 0;
}
