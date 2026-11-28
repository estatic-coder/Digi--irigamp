#include "audio_io.h"
#include "audio_ringbuffer.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <alsa/asoundlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <math.h>
#include <stdatomic.h>
#include <time.h>

#define MAX_BLOCK_FRAMES 4096
#define LOOPBACK_WINDOW_NS 450000000LL

struct AudioBackend {
    AudioConfig config;
    AudioProcessCallback callback;
    void *user_data;

    atomic_bool running;
    bool stop_requested;
    atomic_bool recovery_needed;
    atomic_int xrun_count;
    double theoretical_latency_ms;
    char last_error[256];
    char resolved_input_id[128];
    char resolved_input_port[64];
    char resolved_output_id[128];

    // PipeWire backend state
    struct pw_thread_loop *pw_loop;
    struct pw_stream *pw_cap_stream;
    struct pw_stream *pw_play_stream;
    AudioRingBuffer cap_rb;
    atomic_int cap_channels;
    atomic_uint last_cap_frames;
    FILE *test_wav_file;

    // Measured PipeWire timing & RT callback performance (nanoseconds / microseconds)
    atomic_bool pw_timing_valid;
    atomic_uint_least64_t pw_measured_lat_ns;
    atomic_uint_least64_t cb_avg_ns;
    atomic_uint_least64_t cb_max_ns;

    // Loopback round-trip measurement state (non-blocking atomic handshake)
    // 0 = idle, 1 = armed (waiting playback inject), 2 = sent (waiting capture peak), 3 = done
    atomic_int lb_state;
    atomic_int_least64_t lb_tx_ns;
    atomic_int_least64_t lb_rx_ns;
    atomic_int lb_pulse_samples_left;
    double last_loopback_ms;

    // Pre-allocated RT DSP scratch buffers (never malloc on RT thread)
    float scratch_in[MAX_BLOCK_FRAMES];
    float scratch_out_l[MAX_BLOCK_FRAMES];
    float scratch_out_r[MAX_BLOCK_FRAMES];

    // ALSA direct fallback state
    pthread_t alsa_thread;
    snd_pcm_t *cap_handle;
    snd_pcm_t *play_handle;
};

static bool g_pw_initialized = false;

static int64_t monotonic_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
}

static void read_test_wav_frames(FILE *f, float *out, int n_frames) {
    if (!f) {
        memset(out, 0, (size_t)n_frames * sizeof(float));
        return;
    }
    int16_t raw[MAX_BLOCK_FRAMES];
    int got = (int)fread(raw, sizeof(int16_t), (size_t)n_frames, f);
    if (got < n_frames) {
        fseek(f, 44, SEEK_SET);
        int rem = (int)fread(raw + got, sizeof(int16_t), (size_t)(n_frames - got), f);
        for (int i = got + rem; i < n_frames; i++) raw[i] = 0;
    }
    for (int i = 0; i < n_frames; i++) {
        out[i] = (float)raw[i] / 32768.0f;
    }
}

/* ============================================================================
 * Native PipeWire Real-Time Callbacks
 * ============================================================================ */

static void on_pw_capture_param_changed(void *userdata, uint32_t id, const struct spa_pod *param) {
    AudioBackend *ab = (AudioBackend *)userdata;
    if (!param || id != SPA_PARAM_Format) return;

    struct spa_audio_info_raw info;
    memset(&info, 0, sizeof(info));
    if (spa_format_audio_raw_parse(param, &info) >= 0) {
        if (info.channels >= 1 && info.channels <= 16) {
            atomic_store_explicit(&ab->cap_channels, (int)info.channels, memory_order_relaxed);
        }
    }
}

static void on_pw_capture_process(void *userdata) {
    AudioBackend *ab = (AudioBackend *)userdata;
    struct pw_buffer *b = pw_stream_dequeue_buffer(ab->pw_cap_stream);
    if (!b) return;

    struct spa_buffer *buf = b->buffer;
    if (!buf->datas[0].data) {
        pw_stream_queue_buffer(ab->pw_cap_stream, b);
        return;
    }
    const float *src = (const float *)((const uint8_t *)buf->datas[0].data + buf->datas[0].chunk->offset);

    int neg_ch = atomic_load_explicit(&ab->cap_channels, memory_order_relaxed);
    uint32_t stride = buf->datas[0].chunk->stride;
    if (stride == 0) stride = (uint32_t)sizeof(float) * (uint32_t)(neg_ch > 0 ? neg_ch : 1);
    uint32_t ch_count = stride / (uint32_t)sizeof(float);
    if (ch_count == 0) ch_count = 1;
    uint32_t n_frames = buf->datas[0].chunk->size / stride;
    if (n_frames > MAX_BLOCK_FRAMES) n_frames = MAX_BLOCK_FRAMES;
    if (n_frames > 0) atomic_store_explicit(&ab->last_cap_frames, n_frames, memory_order_relaxed);

    int lb = atomic_load_explicit(&ab->lb_state, memory_order_acquire);
    int64_t cap_block_ns = (lb == 2) ? monotonic_now_ns() : 0;

    // Extract Channel 0 directly (mono guitar signal from iRig sleeve / CTIA mic conductor)
    for (uint32_t i = 0; i < n_frames; i++) {
        float s = src[i * ch_count];
        ab->scratch_in[i] = s;
        if (lb == 2 && fabsf(s) >= 0.08f) {
            int64_t tx_ns = atomic_load_explicit(&ab->lb_tx_ns, memory_order_relaxed);
            int64_t sample_offset_ns = ((int64_t)i * 1000000000LL) / (int64_t)ab->config.sample_rate;
            int64_t rx_ns = cap_block_ns + sample_offset_ns;
            if (rx_ns > tx_ns) {
                atomic_store_explicit(&ab->lb_rx_ns, rx_ns, memory_order_release);
                atomic_store_explicit(&ab->lb_state, 3, memory_order_release);
                lb = 3;
            }
        }
    }

    uint32_t written = ringbuffer_write(&ab->cap_rb, ab->scratch_in, n_frames);
    if (written < n_frames) {
        atomic_fetch_add(&ab->xrun_count, 1);
    }

    pw_stream_queue_buffer(ab->pw_cap_stream, b);
}

static uint64_t compute_pw_stream_delay_ns(struct pw_stream *stream, uint32_t sample_rate) {
    if (!stream || sample_rate == 0) return 0;
    struct pw_time pt;
    memset(&pt, 0, sizeof(pt));
    if (pw_stream_get_time_n(stream, &pt, sizeof(pt)) != 0 || pt.rate.denom <= 0) {
        return 0;
    }
    int64_t delay_ticks = pt.delay;
    if (delay_ticks < 0) delay_ticks = 0;
    double delay_sec = (double)delay_ticks * (double)pt.rate.num / (double)pt.rate.denom;
    double q_sec = ((double)pt.queued + (double)pt.buffered) / (double)sample_rate;
    double total_ns = (delay_sec + q_sec) * 1e9;
    return total_ns > 0.0 ? (uint64_t)total_ns : 0;
}

static void on_pw_playback_process(void *userdata) {
    AudioBackend *ab = (AudioBackend *)userdata;
    struct pw_buffer *b = pw_stream_dequeue_buffer(ab->pw_play_stream);
    if (!b) return;

    struct spa_buffer *buf = b->buffer;
    float *dst = (float *)buf->datas[0].data;
    if (!dst) {
        pw_stream_queue_buffer(ab->pw_play_stream, b);
        return;
    }

    uint32_t stride = sizeof(float) * 2; // Stereo output
    uint32_t max_frames = buf->datas[0].maxsize / stride;
    uint32_t n_frames = (uint32_t)ab->config.buffer_size;
    if (b->requested > 0) n_frames = (uint32_t)b->requested;
    if (n_frames > max_frames) n_frames = max_frames;
    if (n_frames > MAX_BLOCK_FRAMES) n_frames = MAX_BLOCK_FRAMES;

    uint32_t avail_rb = 0;
    if (ab->config.use_test_file) {
        read_test_wav_frames(ab->test_wav_file, ab->scratch_in, (int)n_frames);
    } else {
        avail_rb = ringbuffer_available_read(&ab->cap_rb);
        // Keep tight low-latency bound: never let capture queue drift > 2 blocks ahead of consumer
        uint32_t cap_blk = atomic_load_explicit(&ab->last_cap_frames, memory_order_relaxed);
        uint32_t base_blk = (cap_blk > n_frames) ? cap_blk : n_frames;
        uint32_t max_queued = base_blk * 2;
        if (avail_rb > max_queued && avail_rb > n_frames) {
            uint32_t skip = avail_rb - base_blk;
            if (skip > MAX_BLOCK_FRAMES) skip = MAX_BLOCK_FRAMES;
            ringbuffer_read(&ab->cap_rb, ab->scratch_in, skip);
            avail_rb = ringbuffer_available_read(&ab->cap_rb);
        }
        uint32_t got = ringbuffer_read(&ab->cap_rb, ab->scratch_in, n_frames);
        if (got < n_frames) {
            memset(ab->scratch_in + got, 0, (size_t)(n_frames - got) * sizeof(float));
        }
    }

    int64_t t0 = monotonic_now_ns();
    if (ab->callback) {
        ab->callback(ab->scratch_in, ab->scratch_out_l, ab->scratch_out_r, (int)n_frames, ab->user_data);
    } else {
        memcpy(ab->scratch_out_l, ab->scratch_in, (size_t)n_frames * sizeof(float));
        memcpy(ab->scratch_out_r, ab->scratch_in, (size_t)n_frames * sizeof(float));
    }
    int64_t elapsed_ns = monotonic_now_ns() - t0;
    if (elapsed_ns >= 0) {
        uint64_t prev_avg = atomic_load_explicit(&ab->cb_avg_ns, memory_order_relaxed);
        uint64_t next_avg = (prev_avg == 0) ? (uint64_t)elapsed_ns
                                            : (uint64_t)(0.95 * (double)prev_avg + 0.05 * (double)elapsed_ns);
        atomic_store_explicit(&ab->cb_avg_ns, next_avg, memory_order_relaxed);
        uint64_t prev_max = atomic_load_explicit(&ab->cb_max_ns, memory_order_relaxed);
        if ((uint64_t)elapsed_ns > prev_max) {
            atomic_store_explicit(&ab->cb_max_ns, (uint64_t)elapsed_ns, memory_order_relaxed);
        }
    }

    // Optional loopback latency test pulse injection (bypassing DSP effects cleanly)
    int lb = atomic_load_explicit(&ab->lb_state, memory_order_acquire);
    if (lb == 1) {
        atomic_store_explicit(&ab->lb_tx_ns, monotonic_now_ns(), memory_order_relaxed);
        atomic_store_explicit(&ab->lb_pulse_samples_left, 8, memory_order_relaxed);
        atomic_store_explicit(&ab->lb_state, 2, memory_order_release);
        lb = 2;
    }

    int pulse_rem = atomic_load_explicit(&ab->lb_pulse_samples_left, memory_order_relaxed);
    for (uint32_t i = 0; i < n_frames; i++) {
        float l = ab->scratch_out_l[i];
        float r = ab->scratch_out_r[i];
        if (pulse_rem > 0) {
            float burst = (pulse_rem >= 5) ? 0.65f : -0.65f;
            l = burst;
            r = burst;
            pulse_rem--;
        }
        dst[i * 2 + 0] = l;
        dst[i * 2 + 1] = r;
    }
    atomic_store_explicit(&ab->lb_pulse_samples_left, pulse_rem, memory_order_relaxed);

    b->size = n_frames;
    buf->datas[0].chunk->offset = 0;
    buf->datas[0].chunk->stride = stride;
    buf->datas[0].chunk->size = n_frames * stride;

    // Query live graph + ringbuffer timing (RT-safe in PipeWire)
    uint64_t cap_ns = ab->pw_cap_stream ? compute_pw_stream_delay_ns(ab->pw_cap_stream, ab->config.sample_rate) : 0;
    uint64_t play_ns = compute_pw_stream_delay_ns(ab->pw_play_stream, ab->config.sample_rate);
    uint64_t rb_ns = (uint64_t)(((double)avail_rb / (double)ab->config.sample_rate) * 1e9);
    if (play_ns > 0 || cap_ns > 0) {
        atomic_store_explicit(&ab->pw_measured_lat_ns, cap_ns + play_ns + rb_ns, memory_order_relaxed);
        atomic_store_explicit(&ab->pw_timing_valid, true, memory_order_relaxed);
    }

    pw_stream_queue_buffer(ab->pw_play_stream, b);
}

static void on_pw_state_changed(void *userdata, enum pw_stream_state old, enum pw_stream_state state, const char *error) {
    AudioBackend *ab = (AudioBackend *)userdata;
    (void)old;
    if (state == PW_STREAM_STATE_ERROR) {
        snprintf(ab->last_error, sizeof(ab->last_error), "PipeWire stream error: %s",
                 error ? error : "disconnected");
        printf("[PipeWire] %s\n", ab->last_error);
        atomic_store_explicit(&ab->running, false, memory_order_release);
        atomic_store_explicit(&ab->recovery_needed, true, memory_order_release);
    }
}

static const struct pw_stream_events g_cap_events = {
    PW_VERSION_STREAM_EVENTS,
    .state_changed = on_pw_state_changed,
    .param_changed = on_pw_capture_param_changed,
    .process = on_pw_capture_process,
};

static const struct pw_stream_events g_play_events = {
    PW_VERSION_STREAM_EVENTS,
    .state_changed = on_pw_state_changed,
    .process = on_pw_playback_process,
};

static bool start_pipewire_backend(AudioBackend *ab) {
    if (!g_pw_initialized) {
        pw_init(NULL, NULL);
        g_pw_initialized = true;
    }

    if (!ringbuffer_init(&ab->cap_rb, 32768)) {
        snprintf(ab->last_error, sizeof(ab->last_error), "Failed to allocate ringbuffer");
        return false;
    }

    if (ab->config.use_test_file && strlen(ab->config.test_file_path) > 0) {
        ab->test_wav_file = fopen(ab->config.test_file_path, "rb");
        if (ab->test_wav_file) {
            fseek(ab->test_wav_file, 44, SEEK_SET);
        } else {
            snprintf(ab->last_error, sizeof(ab->last_error), "Cannot open test WAV: %.220s", ab->config.test_file_path);
        }
    }

    // Resolve target input node cleanly and reject monitor sources to prevent feedback loops
    char effective_target[128] = {0};
    char effective_port[64] = {0};
    if (strcmp(ab->config.input_device, "built_in_headset_jack") == 0) {
        if (audio_resolve_headset_pw_target(effective_target, sizeof(effective_target),
                                            effective_port, sizeof(effective_port))) {
            snprintf(ab->resolved_input_id, sizeof(ab->resolved_input_id), "%s", effective_target);
            snprintf(ab->resolved_input_port, sizeof(ab->resolved_input_port), "%s", effective_port);
        } else {
            snprintf(effective_target, sizeof(effective_target), "default");
            snprintf(ab->resolved_input_id, sizeof(ab->resolved_input_id), "default");
        }
    } else if (strstr(ab->config.input_device, ".monitor") != NULL) {
        snprintf(ab->last_error, sizeof(ab->last_error),
                 "Blocked monitor source '%s' as input to prevent output feedback", ab->config.input_device);
        printf("[PipeWire] %s\n", ab->last_error);
        snprintf(effective_target, sizeof(effective_target), "default");
        snprintf(ab->resolved_input_id, sizeof(ab->resolved_input_id), "default");
    } else {
        snprintf(effective_target, sizeof(effective_target), "%s", ab->config.input_device);
        snprintf(ab->resolved_input_id, sizeof(ab->resolved_input_id), "%s", ab->config.input_device);
    }

    ab->pw_loop = pw_thread_loop_new("antigravity-guitar-dsp", NULL);
    if (!ab->pw_loop) {
        snprintf(ab->last_error, sizeof(ab->last_error), "Failed to create PipeWire thread loop");
        ringbuffer_free(&ab->cap_rb);
        return false;
    }

    pw_thread_loop_lock(ab->pw_loop);

    char latency_str[32];
    char quantum_str[16];
    char rate_str[32];
    snprintf(latency_str, sizeof(latency_str), "%d/%u", ab->config.buffer_size, ab->config.sample_rate);
    snprintf(quantum_str, sizeof(quantum_str), "%d", ab->config.buffer_size);
    snprintf(rate_str, sizeof(rate_str), "1/%u", ab->config.sample_rate);

    uint8_t pod_buf[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(pod_buf, sizeof(pod_buf));

    // 1. Setup Capture Stream (unless test_file)
    if (!ab->config.use_test_file) {
        struct pw_properties *cap_props = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio",
            PW_KEY_MEDIA_CATEGORY, "Capture",
            PW_KEY_MEDIA_ROLE, "DSP",
            PW_KEY_STREAM_IS_LIVE, "true",
            PW_KEY_STREAM_CAPTURE_SINK, "false",
            PW_KEY_STREAM_DONT_REMIX, "true",
            PW_KEY_NODE_GROUP, "antigravity_guitar_duplex",
            PW_KEY_NODE_FORCE_QUANTUM, quantum_str,
            PW_KEY_NODE_NAME, "antigravity_guitar_in",
            PW_KEY_NODE_DESCRIPTION, "Antigravity Guitar Amp Input (iRig)",
            PW_KEY_NODE_LATENCY, latency_str,
            PW_KEY_NODE_RATE, rate_str,
            NULL
        );
        if (strlen(effective_target) > 0 &&
            strcmp(effective_target, "default") != 0 &&
            strncmp(effective_target, "hw:", 3) != 0) {
            pw_properties_set(cap_props, PW_KEY_TARGET_OBJECT, effective_target);
        }

        atomic_store(&ab->cap_channels, 2);
        ab->pw_cap_stream = pw_stream_new_simple(
            pw_thread_loop_get_loop(ab->pw_loop),
            "Guitar In (iRig)",
            cap_props,
            &g_cap_events,
            ab
        );

        const struct spa_pod *cap_params[1];
        cap_params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat,
            &SPA_AUDIO_INFO_RAW_INIT(
                .format = SPA_AUDIO_FORMAT_F32,
                .rate = ab->config.sample_rate
            ));

        if (pw_stream_connect(ab->pw_cap_stream,
                              PW_DIRECTION_INPUT,
                              PW_ID_ANY,
                              PW_STREAM_FLAG_AUTOCONNECT |
                              PW_STREAM_FLAG_MAP_BUFFERS |
                              PW_STREAM_FLAG_RT_PROCESS,
                              cap_params, 1) < 0) {
            snprintf(ab->last_error, sizeof(ab->last_error), "Failed to connect PipeWire capture stream");
            pw_thread_loop_unlock(ab->pw_loop);
            return false;
        }
    }

    // 2. Setup Playback Stream (Stereo output to OS Default / Selected Sink)
    char resolved_out[128] = {0};
    if (strcmp(ab->config.output_device, "default") == 0) {
        FILE *dfp = popen("pactl get-default-sink 2>/dev/null", "r");
        if (dfp) {
            if (fgets(resolved_out, sizeof(resolved_out), dfp)) {
                size_t len = strlen(resolved_out);
                while (len > 0 && (resolved_out[len - 1] == '\n' || resolved_out[len - 1] == '\r' || resolved_out[len - 1] == ' ')) {
                    resolved_out[--len] = '\0';
                }
            }
            pclose(dfp);
        }
        if (strlen(resolved_out) == 0 || strcmp(resolved_out, "@DEFAULT_SINK@") == 0 || strcmp(resolved_out, "auto_null") == 0) {
            char port_tmp[64] = {0};
            audio_resolve_analog_pw_sink(resolved_out, sizeof(resolved_out), port_tmp, sizeof(port_tmp), false);
        }
    } else {
        snprintf(resolved_out, sizeof(resolved_out), "%s", ab->config.output_device);
    }
    snprintf(ab->resolved_output_id, sizeof(ab->resolved_output_id), "%s",
             strlen(resolved_out) > 0 ? resolved_out : ab->config.output_device);

    struct pw_properties *play_props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, "Playback",
        PW_KEY_MEDIA_ROLE, "DSP",
        PW_KEY_STREAM_IS_LIVE, "true",
        PW_KEY_NODE_GROUP, "antigravity_guitar_duplex",
        PW_KEY_NODE_FORCE_QUANTUM, quantum_str,
        PW_KEY_NODE_NAME, "antigravity_guitar_out",
        PW_KEY_NODE_DESCRIPTION, "VOLTARA Guitar Amp Output",
        PW_KEY_NODE_LATENCY, latency_str,
        PW_KEY_NODE_RATE, rate_str,
        NULL
    );
    if (strlen(resolved_out) > 0 &&
        strcmp(resolved_out, "default") != 0 &&
        strncmp(resolved_out, "hw:", 3) != 0) {
        pw_properties_set(play_props, PW_KEY_TARGET_OBJECT, resolved_out);
    }

    ab->pw_play_stream = pw_stream_new_simple(
        pw_thread_loop_get_loop(ab->pw_loop),
        "Guitar Amp Out",
        play_props,
        &g_play_events,
        ab
    );

    b = SPA_POD_BUILDER_INIT(pod_buf, sizeof(pod_buf));
    const struct spa_pod *play_params[1];
    play_params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat,
        &SPA_AUDIO_INFO_RAW_INIT(
            .format = SPA_AUDIO_FORMAT_F32,
            .channels = 2,
            .rate = ab->config.sample_rate,
            .position = { SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR }
        ));

    if (pw_stream_connect(ab->pw_play_stream,
                          PW_DIRECTION_OUTPUT,
                          PW_ID_ANY,
                          PW_STREAM_FLAG_AUTOCONNECT |
                          PW_STREAM_FLAG_MAP_BUFFERS |
                          PW_STREAM_FLAG_RT_PROCESS,
                          play_params, 1) < 0) {
        snprintf(ab->last_error, sizeof(ab->last_error), "Failed to connect PipeWire playback stream");
        pw_thread_loop_unlock(ab->pw_loop);
        return false;
    }

    pw_thread_loop_unlock(ab->pw_loop);

    if (pw_thread_loop_start(ab->pw_loop) < 0) {
        snprintf(ab->last_error, sizeof(ab->last_error), "Failed to start PipeWire thread loop");
        return false;
    }

    atomic_store_explicit(&ab->running, true, memory_order_release);
    atomic_store_explicit(&ab->recovery_needed, false, memory_order_release);
    printf("[PipeWire Native] Started Duplex DSP (%u Hz, quantum=%d frames, nominal buffer=%.2f ms)\n",
           ab->config.sample_rate, ab->config.buffer_size, ab->theoretical_latency_ms);
    return true;
}

/* ============================================================================
 * Direct ALSA Real-Time Thread (for hw:X,Y Purist Bypass)
 * ============================================================================ */

static void *alsa_thread_func(void *arg) {
    AudioBackend *ab = (AudioBackend *)arg;
    int frames = ab->config.buffer_size;
    int rate = (int)ab->config.sample_rate;

    short *in_raw = calloc((size_t)frames * 2, sizeof(short));
    short *out_raw = calloc((size_t)frames * 2, sizeof(short));

    if (ab->play_handle) {
        for (int p = 0; p < 2; p++) {
            snd_pcm_writei(ab->play_handle, out_raw, (snd_pcm_uframes_t)frames);
        }
    }

    atomic_store_explicit(&ab->running, true, memory_order_release);
    atomic_store_explicit(&ab->recovery_needed, false, memory_order_release);
    printf("[ALSA Direct] Real-time loop started (%d Hz, period=%d frames, nominal=%.2f ms)\n",
           rate, frames, ab->theoretical_latency_ms);

    while (!ab->stop_requested) {
        if (ab->config.use_test_file && ab->test_wav_file) {
            read_test_wav_frames(ab->test_wav_file, ab->scratch_in, frames);
            if (!ab->play_handle) {
                usleep((useconds_t)((double)frames * 1000000.0 / rate));
            }
        } else if (ab->cap_handle) {
            int r = (int)snd_pcm_readi(ab->cap_handle, in_raw, (snd_pcm_uframes_t)frames);
            if (r < 0) {
                atomic_fetch_add(&ab->xrun_count, 1);
                if (snd_pcm_recover(ab->cap_handle, r, 1) < 0) {
                    atomic_store_explicit(&ab->recovery_needed, true, memory_order_release);
                    break;
                }
                continue;
            }
            int lb = atomic_load_explicit(&ab->lb_state, memory_order_acquire);
            int64_t cap_ns = (lb == 2) ? monotonic_now_ns() : 0;
            for (int i = 0; i < r; i++) {
                float s = (float)in_raw[i * 2] / 32768.0f;
                ab->scratch_in[i] = s;
                if (lb == 2 && fabsf(s) >= 0.08f) {
                    int64_t tx_ns = atomic_load_explicit(&ab->lb_tx_ns, memory_order_relaxed);
                    int64_t rx_ns = cap_ns + ((int64_t)i * 1000000000LL) / rate;
                    if (rx_ns > tx_ns) {
                        atomic_store_explicit(&ab->lb_rx_ns, rx_ns, memory_order_release);
                        atomic_store_explicit(&ab->lb_state, 3, memory_order_release);
                        lb = 3;
                    }
                }
            }
        } else {
            memset(ab->scratch_in, 0, (size_t)frames * sizeof(float));
            usleep((useconds_t)((double)frames * 1000000.0 / rate));
        }

        int64_t t0 = monotonic_now_ns();
        if (ab->callback) {
            ab->callback(ab->scratch_in, ab->scratch_out_l, ab->scratch_out_r, frames, ab->user_data);
        } else {
            memcpy(ab->scratch_out_l, ab->scratch_in, (size_t)frames * sizeof(float));
            memcpy(ab->scratch_out_r, ab->scratch_in, (size_t)frames * sizeof(float));
        }
        int64_t elapsed_ns = monotonic_now_ns() - t0;
        if (elapsed_ns >= 0) {
            uint64_t prev_avg = atomic_load_explicit(&ab->cb_avg_ns, memory_order_relaxed);
            uint64_t next_avg = (prev_avg == 0) ? (uint64_t)elapsed_ns
                                                : (uint64_t)(0.95 * (double)prev_avg + 0.05 * (double)elapsed_ns);
            atomic_store_explicit(&ab->cb_avg_ns, next_avg, memory_order_relaxed);
            uint64_t prev_max = atomic_load_explicit(&ab->cb_max_ns, memory_order_relaxed);
            if ((uint64_t)elapsed_ns > prev_max) {
                atomic_store_explicit(&ab->cb_max_ns, (uint64_t)elapsed_ns, memory_order_relaxed);
            }
        }

        int lb = atomic_load_explicit(&ab->lb_state, memory_order_acquire);
        if (lb == 1) {
            atomic_store_explicit(&ab->lb_tx_ns, monotonic_now_ns(), memory_order_relaxed);
            atomic_store_explicit(&ab->lb_pulse_samples_left, 8, memory_order_relaxed);
            atomic_store_explicit(&ab->lb_state, 2, memory_order_release);
        }
        int pulse_rem = atomic_load_explicit(&ab->lb_pulse_samples_left, memory_order_relaxed);

        if (ab->play_handle) {
            for (int i = 0; i < frames; i++) {
                float sl = ab->scratch_out_l[i];
                float sr = ab->scratch_out_r[i];
                if (pulse_rem > 0) {
                    float burst = (pulse_rem >= 5) ? 0.65f : -0.65f;
                    sl = burst;
                    sr = burst;
                    pulse_rem--;
                }
                if (sl > 1.0f) sl = 1.0f; else if (sl < -1.0f) sl = -1.0f;
                if (sr > 1.0f) sr = 1.0f; else if (sr < -1.0f) sr = -1.0f;
                out_raw[i * 2 + 0] = (short)(sl * 32767.0f);
                out_raw[i * 2 + 1] = (short)(sr * 32767.0f);
            }
            atomic_store_explicit(&ab->lb_pulse_samples_left, pulse_rem, memory_order_relaxed);
            int w = (int)snd_pcm_writei(ab->play_handle, out_raw, (snd_pcm_uframes_t)frames);
            if (w < 0) {
                atomic_fetch_add(&ab->xrun_count, 1);
                if (snd_pcm_recover(ab->play_handle, w, 1) < 0) {
                    atomic_store_explicit(&ab->recovery_needed, true, memory_order_release);
                    break;
                }
                snd_pcm_writei(ab->play_handle, out_raw, (snd_pcm_uframes_t)frames);
            }
        }
    }

    free(in_raw);
    free(out_raw);
    atomic_store_explicit(&ab->running, false, memory_order_release);
    return NULL;
}

static bool configure_alsa_pcm(snd_pcm_t *handle, uint32_t rate, int period_frames, int periods) {
    snd_pcm_hw_params_t *params;
    snd_pcm_hw_params_alloca(&params);
    if (snd_pcm_hw_params_any(handle, params) < 0) return false;
    if (snd_pcm_hw_params_set_access(handle, params, SND_PCM_ACCESS_RW_INTERLEAVED) < 0) return false;
    if (snd_pcm_hw_params_set_format(handle, params, SND_PCM_FORMAT_S16_LE) < 0) return false;
    if (snd_pcm_hw_params_set_channels(handle, params, 2) < 0) return false;
    unsigned int r = rate;
    snd_pcm_hw_params_set_rate_near(handle, params, &r, 0);
    snd_pcm_uframes_t p = (snd_pcm_uframes_t)period_frames;
    snd_pcm_hw_params_set_period_size_near(handle, params, &p, 0);
    snd_pcm_uframes_t buf = p * (snd_pcm_uframes_t)periods;
    snd_pcm_hw_params_set_buffer_size_near(handle, params, &buf);
    if (snd_pcm_hw_params(handle, params) < 0) return false;

    snd_pcm_sw_params_t *swparams;
    snd_pcm_sw_params_alloca(&swparams);
    snd_pcm_sw_params_current(handle, swparams);
    snd_pcm_sw_params_set_start_threshold(handle, swparams, p * 2);
    snd_pcm_sw_params(handle, swparams);

    snd_pcm_prepare(handle);
    return true;
}

static bool start_alsa_direct_backend(AudioBackend *ab) {
    int err;
    atomic_store(&ab->cap_channels, 2);
    if (ab->config.use_test_file && strlen(ab->config.test_file_path) > 0) {
        ab->test_wav_file = fopen(ab->config.test_file_path, "rb");
        if (ab->test_wav_file) fseek(ab->test_wav_file, 44, SEEK_SET);
    } else {
        const char *cap_dev = (strlen(ab->config.input_device) > 0 &&
                               strncmp(ab->config.input_device, "hw:", 3) == 0)
                              ? ab->config.input_device : "hw:1,0";
        snprintf(ab->resolved_input_id, sizeof(ab->resolved_input_id), "%s", cap_dev);
        if ((err = snd_pcm_open(&ab->cap_handle, cap_dev, SND_PCM_STREAM_CAPTURE, 0)) < 0) {
            snprintf(ab->last_error, sizeof(ab->last_error), "ALSA capture open failed (%s): %s", cap_dev, snd_strerror(err));
            printf("[ALSA Direct] %s\n", ab->last_error);
            return false;
        }
        configure_alsa_pcm(ab->cap_handle, ab->config.sample_rate, ab->config.buffer_size, 3);
    }

    const char *play_dev = (strlen(ab->config.output_device) > 0 &&
                            strncmp(ab->config.output_device, "hw:", 3) == 0)
                           ? ab->config.output_device : "hw:1,0";
    snprintf(ab->resolved_output_id, sizeof(ab->resolved_output_id), "%s", play_dev);
    if ((err = snd_pcm_open(&ab->play_handle, play_dev, SND_PCM_STREAM_PLAYBACK, 0)) < 0) {
        snprintf(ab->last_error, sizeof(ab->last_error), "ALSA playback open failed (%s): %s", play_dev, snd_strerror(err));
        printf("[ALSA Direct] %s\n", ab->last_error);
        if (ab->cap_handle) { snd_pcm_close(ab->cap_handle); ab->cap_handle = NULL; }
        return false;
    }
    configure_alsa_pcm(ab->play_handle, ab->config.sample_rate, ab->config.buffer_size, 4);

    if (pthread_create(&ab->alsa_thread, NULL, alsa_thread_func, ab) != 0) {
        snprintf(ab->last_error, sizeof(ab->last_error), "Failed to spawn ALSA thread");
        return false;
    }
    struct sched_param sp = {.sched_priority = 50};
    pthread_setschedparam(ab->alsa_thread, SCHED_FIFO, &sp);
    return true;
}

/* ============================================================================
 * Public AudioBackend Lifecycle & Telemetry API
 * ============================================================================ */

AudioBackend *audio_backend_create(const AudioConfig *config, AudioProcessCallback callback, void *user_data) {
    AudioBackend *ab = calloc(1, sizeof(AudioBackend));
    if (!ab) return NULL;
    ab->config = *config;
    if (ab->config.buffer_size < 32) ab->config.buffer_size = 128;
    if (ab->config.buffer_size > MAX_BLOCK_FRAMES) ab->config.buffer_size = MAX_BLOCK_FRAMES;
    if (ab->config.sample_rate == 0) ab->config.sample_rate = 48000;
    ab->callback = callback;
    ab->user_data = user_data;
    atomic_init(&ab->running, false);
    atomic_init(&ab->recovery_needed, false);
    atomic_init(&ab->xrun_count, 0);
    atomic_init(&ab->cap_channels, 2);
    atomic_init(&ab->last_cap_frames, (unsigned int)ab->config.buffer_size);
    atomic_init(&ab->pw_timing_valid, false);
    atomic_init(&ab->pw_measured_lat_ns, 0);
    atomic_init(&ab->cb_avg_ns, 0);
    atomic_init(&ab->cb_max_ns, 0);
    atomic_init(&ab->lb_state, 0);
    atomic_init(&ab->lb_tx_ns, 0);
    atomic_init(&ab->lb_rx_ns, 0);
    atomic_init(&ab->lb_pulse_samples_left, 0);
    ab->last_loopback_ms = -1.0;
    ab->theoretical_latency_ms = (double)ab->config.buffer_size * 2.0 * 1000.0 / ab->config.sample_rate;
    snprintf(ab->last_error, sizeof(ab->last_error), "OK");
    snprintf(ab->resolved_input_id, sizeof(ab->resolved_input_id), "%s", ab->config.input_device);
    snprintf(ab->resolved_output_id, sizeof(ab->resolved_output_id), "%s", ab->config.output_device);
    return ab;
}

bool audio_backend_start(AudioBackend *ab) {
    if (!ab) return false;
    if (atomic_load_explicit(&ab->running, memory_order_acquire)) return true;

    ab->stop_requested = false;
    atomic_store_explicit(&ab->xrun_count, 0, memory_order_relaxed);
    atomic_store_explicit(&ab->recovery_needed, false, memory_order_relaxed);

    HardwareAudioDiagnostics diag;
    audio_inspect_hardware_jack(&diag);

    if (ab->config.backend_type == BACKEND_PIPEWIRE) {
        if (!ab->config.use_test_file &&
            (strcmp(ab->config.input_device, "built_in_headset_jack") == 0 ||
             strcmp(ab->config.input_device, "default") == 0 ||
             strncmp(ab->config.input_device, "alsa_input.pci", 14) == 0)) {
            audio_ensure_pipewire_analog_jack_route();
        }
        audio_ensure_pipewire_playback_route(ab->config.output_device, ab->config.output_port_mode, diag.headphone_plugged);
        bool ok = start_pipewire_backend(ab);
        if (ok && diag.alc_card_index >= 0 && diag.jack_status != JACK_STATUS_CORB_WEDGED) {
            usleep(80000);
            audio_configure_headset_jack_capture(diag.alc_card_index, NULL);
        }
        if (ok && strlen(ab->resolved_output_id) > 0 &&
            strcmp(ab->resolved_output_id, "default") != 0 &&
            strncmp(ab->resolved_output_id, "hw:", 3) != 0) {
            // Poll briefly until PipeWire registers antigravity_guitar_out ports & unmute/link cleanly
            bool linked = false;
            for (int attempt = 0; attempt < 8 && !linked; attempt++) {
                FILE *lfp = popen("pw-link -o 2>/dev/null", "r");
                if (lfp) {
                    char lbuf[256];
                    while (fgets(lbuf, sizeof(lbuf), lfp)) {
                        if (strstr(lbuf, "antigravity_guitar_out:output_FL")) {
                            linked = true;
                            break;
                        }
                    }
                    pclose(lfp);
                }
                if (!linked) usleep(50000);
            }

            char move_cmd[1024];
            snprintf(move_cmd, sizeof(move_cmd),
                     "for id in $(pactl list short sink-inputs 2>/dev/null | awk '{print $1}'); do "
                     "if pactl list sink-inputs 2>/dev/null | awk -v id=\"Sink Input #\"$id '$0~id{f=1} f&&/antigravity_guitar_out|VOLTARA Guitar Amp Output|Guitar Amp Out/{ok=1;exit} /^Sink Input #/&&$0!~id{f=0} END{exit !ok}'; then "
                     "pactl move-sink-input \"$id\" %s >/dev/null 2>&1; "
                     "pactl set-sink-input-mute \"$id\" 0 >/dev/null 2>&1; "
                     "pactl set-sink-input-volume \"$id\" 100%% >/dev/null 2>&1; fi; done; "
                     "pw-link antigravity_guitar_out:output_FL %s:playback_FL >/dev/null 2>&1; "
                     "pw-link antigravity_guitar_out:output_FR %s:playback_FR >/dev/null 2>&1",
                     ab->resolved_output_id, ab->resolved_output_id, ab->resolved_output_id);
            int rc = system(move_cmd);
            (void)rc;
            audio_ensure_pipewire_playback_route(ab->resolved_output_id, ab->config.output_port_mode, diag.headphone_plugged);
            char status_buf[256] = {0};
            audio_get_playback_status(ab, status_buf, sizeof(status_buf));
            printf("[PipeWire Native] Output status -> %s\n", status_buf);
        }
        return ok;
    } else {
        return start_alsa_direct_backend(ab);
    }
}

void audio_backend_stop(AudioBackend *ab) {
    if (!ab) return;
    ab->stop_requested = true;

    if (ab->pw_loop) {
        pw_thread_loop_stop(ab->pw_loop);
        if (ab->pw_cap_stream) {
            pw_stream_destroy(ab->pw_cap_stream);
            ab->pw_cap_stream = NULL;
        }
        if (ab->pw_play_stream) {
            pw_stream_destroy(ab->pw_play_stream);
            ab->pw_play_stream = NULL;
        }
        pw_thread_loop_destroy(ab->pw_loop);
        ab->pw_loop = NULL;
        ringbuffer_free(&ab->cap_rb);
    }

    if (ab->alsa_thread) {
        pthread_join(ab->alsa_thread, NULL);
        ab->alsa_thread = 0;
    }
    if (ab->cap_handle) {
        snd_pcm_close(ab->cap_handle);
        ab->cap_handle = NULL;
    }
    if (ab->play_handle) {
        snd_pcm_close(ab->play_handle);
        ab->play_handle = NULL;
    }
    if (ab->test_wav_file) {
        fclose(ab->test_wav_file);
        ab->test_wav_file = NULL;
    }
    atomic_store_explicit(&ab->running, false, memory_order_release);
}

void audio_backend_destroy(AudioBackend *ab) {
    if (!ab) return;
    audio_backend_stop(ab);
    free(ab);
}

bool audio_backend_is_running(const AudioBackend *ab) {
    return ab ? atomic_load_explicit(&ab->running, memory_order_acquire) : false;
}

bool audio_backend_needs_recovery(const AudioBackend *ab) {
    return ab ? atomic_load_explicit(&ab->recovery_needed, memory_order_acquire) : false;
}

int audio_backend_get_xrun_count(const AudioBackend *ab) {
    return ab ? atomic_load_explicit(&ab->xrun_count, memory_order_relaxed) : 0;
}

double audio_backend_get_theoretical_latency_ms(const AudioBackend *ab) {
    return ab ? ab->theoretical_latency_ms : 0.0;
}

double audio_backend_get_measured_latency_ms(const AudioBackend *ab) {
    if (!ab) return -1.0;
    if (ab->last_loopback_ms > 0.0) return ab->last_loopback_ms;
    if (atomic_load_explicit(&ab->pw_timing_valid, memory_order_relaxed)) {
        return (double)atomic_load_explicit(&ab->pw_measured_lat_ns, memory_order_relaxed) / 1e6;
    }
    return -1.0; // Never misreport theoretical buffer math as measured latency
}

double audio_backend_get_callback_avg_us(const AudioBackend *ab) {
    return ab ? (double)atomic_load_explicit(&ab->cb_avg_ns, memory_order_relaxed) / 1000.0 : 0.0;
}

double audio_backend_get_callback_max_us(const AudioBackend *ab) {
    return ab ? (double)atomic_load_explicit(&ab->cb_max_ns, memory_order_relaxed) / 1000.0 : 0.0;
}

int audio_backend_get_input_channels(const AudioBackend *ab) {
    return ab ? atomic_load_explicit(&ab->cap_channels, memory_order_relaxed) : 0;
}

const char *audio_backend_get_active_input_id(const AudioBackend *ab) {
    return ab ? ab->resolved_input_id : "";
}

const char *audio_backend_get_active_input_port(const AudioBackend *ab) {
    return ab ? ab->resolved_input_port : "";
}

const char *audio_backend_get_last_error(const AudioBackend *ab) {
    return ab ? ab->last_error : "Null backend";
}

const AudioConfig *audio_backend_get_config(const AudioBackend *ab) {
    return ab ? &ab->config : NULL;
}

bool audio_get_playback_status(const AudioBackend *ab, char *out_buf, size_t out_sz) {
    if (!out_buf || out_sz == 0) return false;
    out_buf[0] = '\0';
    if (!ab) {
        snprintf(out_buf, out_sz, "Backend stopped");
        return false;
    }
    if (ab->config.backend_type == BACKEND_ALSA_DIRECT) {
        snprintf(out_buf, out_sz, "ALSA Direct %s (%s)", ab->resolved_output_id,
                 audio_backend_is_running(ab) ? "LIVE" : "STOPPED");
        return audio_backend_is_running(ab);
    }

    const char *sink = strlen(ab->resolved_output_id) > 0 ? ab->resolved_output_id : ab->config.output_device;
    char port[64] = "default";
    char mute_str[16] = "?";
    char vol_str[32] = "?";
    bool pw_linked = false;

    FILE *fp = popen("pactl list sinks 2>/dev/null", "r");
    if (fp) {
        char line[512];
        bool match = false;
        while (fgets(line, sizeof(line), fp)) {
            if (strncmp(line, "Sink #", 6) == 0) {
                match = false;
            } else if (strstr(line, "Name: ")) {
                const char *v = strstr(line, "Name: ") + 6;
                match = (strncmp(v, sink, strlen(sink)) == 0);
            } else if (match) {
                if (strstr(line, "Mute: ")) {
                    sscanf(strstr(line, "Mute: ") + 6, "%15s", mute_str);
                } else if (strstr(line, "Active Port: ")) {
                    sscanf(strstr(line, "Active Port: ") + 13, "%63s", port);
                } else if (strstr(line, "Volume:") && !strstr(line, "Base Volume")) {
                    const char *pct = strstr(line, "/");
                    if (pct) {
                        int p = 0;
                        if (sscanf(pct + 1, " %d%%", &p) == 1) {
                            snprintf(vol_str, sizeof(vol_str), "%d%%", p);
                        }
                    }
                }
            }
        }
        pclose(fp);
    }

    FILE *lfp = popen("pw-link -l 2>/dev/null", "r");
    if (lfp) {
        char line[256];
        bool in_out = false;
        while (fgets(line, sizeof(line), lfp)) {
            if (line[0] != ' ' && line[0] != '\t') {
                in_out = (strstr(line, "antigravity_guitar_out:output_FL") != NULL);
            } else if (in_out && strstr(line, "|->")) {
                pw_linked = true;
                break;
            }
        }
        pclose(lfp);
    }

    snprintf(out_buf, out_sz, "%s [%s] | Vol %s%s | %s",
             sink, port, vol_str,
             strcmp(mute_str, "yes") == 0 ? " (MUTED!)" : "",
             pw_linked ? "LINKED" : "UNLINKED!");
    return pw_linked;
}

double audio_measure_loopback_latency_ms(AudioBackend *ab, char *out_msg_buf, size_t msg_sz) {
    if (!ab || !audio_backend_is_running(ab) || ab->config.use_test_file) {
        if (out_msg_buf) snprintf(out_msg_buf, msg_sz, "Audio capture stream must be live for loopback test.");
        return -1.0;
    }
    atomic_store_explicit(&ab->lb_rx_ns, 0, memory_order_relaxed);
    atomic_store_explicit(&ab->lb_state, 1, memory_order_release);

    for (int i = 0; i < 45; i++) {
        usleep(10000);
        if (atomic_load_explicit(&ab->lb_state, memory_order_acquire) == 3) {
            int64_t tx = atomic_load_explicit(&ab->lb_tx_ns, memory_order_relaxed);
            int64_t rx = atomic_load_explicit(&ab->lb_rx_ns, memory_order_relaxed);
            double ms = (double)(rx - tx) / 1e6;
            atomic_store_explicit(&ab->lb_state, 0, memory_order_release);
            if (ms > 0.2 && ms < 300.0) {
                ab->last_loopback_ms = ms;
                if (out_msg_buf) {
                    snprintf(out_msg_buf, msg_sz,
                             "Measured electrical loopback round-trip: %.2f ms (nominal buffer %.2f ms)",
                             ms, ab->theoretical_latency_ms);
                }
                return ms;
            }
            break;
        }
    }
    atomic_store_explicit(&ab->lb_state, 0, memory_order_release);
    if (out_msg_buf) {
        snprintf(out_msg_buf, msg_sz,
                 "No loopback impulse detected within 450 ms (connect 3.5mm loopback cable for end-to-end test).");
    }
    return -1.0;
}
