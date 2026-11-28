#ifndef AUDIO_IO_H
#define AUDIO_IO_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef void (*AudioProcessCallback)(const float *in, float *out_l, float *out_r, int frames, void *user_data);

typedef enum {
    BACKEND_PIPEWIRE = 0,
    BACKEND_ALSA_DIRECT = 1
} AudioBackendType;

typedef enum {
    PLAYBACK_PORT_AUTO = 0,       // Follow hardware Headphone Jack sense (do not force headphones on mic-only plug)
    PLAYBACK_PORT_HEADPHONES = 1, // Force 3.5 mm Headphones (iRig jack pass-through)
    PLAYBACK_PORT_SPEAKERS = 2    // Force Laptop Speakers & disable ALSA Auto-Mute Mode
} PlaybackPortMode;

typedef enum {
    LATENCY_PROFILE_SAFE = 0,      // 512 frames (~21.3 ms nominal)
    LATENCY_PROFILE_BALANCED = 1,  // 256 frames (~10.7 ms nominal)
    LATENCY_PROFILE_LOW = 2,       // 128 frames (~5.3 ms nominal)
    LATENCY_PROFILE_ULTRA = 3,     // 64 frames (~2.7 ms nominal)
    LATENCY_PROFILE_CUSTOM = 4     // Explicit buffer_size selection (e.g. 32f)
} LatencyProfile;

typedef enum {
    CAPTURE_DEV_UNKNOWN = 0,
    CAPTURE_DEV_INTERNAL_MIC,
    CAPTURE_DEV_HEADSET_MIC,
    CAPTURE_DEV_USB_MIC,
    CAPTURE_DEV_BLUETOOTH,
    CAPTURE_DEV_SYSTEM_DEFAULT,
    CAPTURE_DEV_TEST_FILE
} CaptureDeviceKind;

typedef enum {
    JACK_STATUS_READY_HEADSET_MIC = 0, // Pin 0x19 / headset mic port active
    JACK_STATUS_INTERNAL_MIC_ONLY = 1, // Codec online, headset jack unplugged or internal mic active
    JACK_STATUS_CORB_WEDGED       = 2, // AMD HDA CORB wedged (Invalid AFG subtree)
    JACK_STATUS_UNKNOWN           = 3
} HardwareJackStatus;

#define MAX_ENDPOINTS 32

typedef struct {
    char id[128];              // PipeWire node name, "built_in_headset_jack", "default", or ALSA "hw:X,Y"
    char name[128];            // Human-friendly description
    char active_port[64];      // Active port name (e.g., "analog-input-mic", "analog-output-headphones")
    char available_ports[128]; // Ports exposed by OS
    int channels;              // Hardware/PipeWire channel count
    CaptureDeviceKind kind;
    bool is_input;
    bool is_pipewire;
    bool is_audio_jack;        // True if matched to built-in 3.5mm analog audio jack interface
    bool is_default;
    bool is_available;         // True only when OS exposes this endpoint/port
} AudioEndpointInfo;

typedef struct {
    HardwareJackStatus jack_status;
    bool headphone_plugged;
    bool headset_mic_plugged;
    bool mic_boost_locked_zero;
    bool headset_port_available;
    bool irig_capture_ready;
    char status_message[256];
    char active_input_route[64];
    char active_pw_source[128];
    char active_pw_port[64];
    char codec_name[64];
    int alc_card_index;        // ALSA card index for built-in analog codec (-1 if unavailable)
    long capture_vol_cur;      // Current ALSA Capture Volume step
    long capture_vol_max;      // Max ALSA Capture Volume step
    long mic_boost_cur;        // Current ALSA Mic Boost step
} HardwareAudioDiagnostics;

typedef struct {
    bool hardware_calibrated;
    int capture_vol_step;         // Calibrated ALSA Capture Volume step (-1 = unset)
    int mic_boost_step;           // Calibrated ALSA Mic Boost step (0 = 0 dB)
    float pipewire_source_vol;    // Calibrated PipeWire source linear gain (<=0 = unset)
    float recommended_in_gain_db; // Recommended DSP input gain trim (dB)
    float noise_floor_db;         // Measured idle RMS floor (dBFS)
    float peak_db;                // Measured playing peak (dBFS)
    float rms_db;                 // Measured playing RMS (dBFS)
    float dc_offset;              // Measured raw pre-DC-blocker bias
    bool clipping_detected;
    bool signal_present;
} InputCalibrationProfile;

typedef struct {
    AudioBackendType backend_type;
    LatencyProfile latency_profile;
    PlaybackPortMode output_port_mode;
    char input_device[128];
    char output_device[128];
    uint32_t sample_rate;
    int buffer_size; // period/quantum size (e.g. 64, 128, 256, 512)
    bool auto_detect_jack;
    bool use_test_file;
    char test_file_path[256];
} AudioConfig;

typedef struct AudioBackend AudioBackend;

AudioBackend *audio_backend_create(const AudioConfig *config, AudioProcessCallback callback, void *user_data);
bool audio_backend_start(AudioBackend *ab);
void audio_backend_stop(AudioBackend *ab);
void audio_backend_destroy(AudioBackend *ab);

bool audio_backend_is_running(const AudioBackend *ab);
bool audio_backend_needs_recovery(const AudioBackend *ab);
int audio_backend_get_xrun_count(const AudioBackend *ab);
double audio_backend_get_theoretical_latency_ms(const AudioBackend *ab);
double audio_backend_get_measured_latency_ms(const AudioBackend *ab);
double audio_backend_get_callback_avg_us(const AudioBackend *ab);
double audio_backend_get_callback_max_us(const AudioBackend *ab);
int audio_backend_get_input_channels(const AudioBackend *ab);
const char *audio_backend_get_active_input_id(const AudioBackend *ab);
const char *audio_backend_get_active_input_port(const AudioBackend *ab);
const char *audio_backend_get_last_error(const AudioBackend *ab);
const AudioConfig *audio_backend_get_config(const AudioBackend *ab);

// Hardware discovery, jack status diagnostics, and safe PipeWire/ALSA routing
int audio_enumerate_endpoints(AudioEndpointInfo *endpoints, int max_count);
void audio_inspect_hardware_jack(HardwareAudioDiagnostics *diag);
bool audio_poll_jack_state_fast(int card_index, bool *out_hp_plugged, bool *out_mic_plugged, HardwareJackStatus *out_status);
void audio_enforce_clean_irig_mixer(int card_index);
void audio_configure_headset_jack_capture(int card_index, const InputCalibrationProfile *cal);
bool audio_ensure_pipewire_analog_jack_route(void);
bool audio_ensure_pipewire_analog_playback_route(bool hp_plugged);
bool audio_ensure_pipewire_playback_route(const char *target_sink, PlaybackPortMode port_mode, bool hp_plugged);
bool audio_get_playback_status(const AudioBackend *ab, char *out_buf, size_t out_sz);
bool audio_resolve_analog_pw_sink(char *node_out, size_t node_sz, char *port_out, size_t port_sz, bool hp_plugged);
bool audio_apply_capture_gain_step(int card_index, int step, float pw_vol);
bool audio_resolve_headset_pw_target(char *node_out, size_t node_sz, char *port_out, size_t port_sz);
int audio_buffer_size_for_profile(LatencyProfile profile, int fallback_size);

// Calibration & audio configuration persistence
bool audio_save_calibration_profile(const char *path, const InputCalibrationProfile *cal, const AudioConfig *cfg);
bool audio_load_calibration_profile(const char *path, InputCalibrationProfile *cal, AudioConfig *cfg);

// Loopback electrical latency test helper (ALSA or PipeWire round-trip chirp correlation)
double audio_measure_loopback_latency_ms(AudioBackend *ab, char *out_msg_buf, size_t msg_sz);

// Legacy CLI helper
void audio_backend_list_devices(void);

#endif // AUDIO_IO_H
