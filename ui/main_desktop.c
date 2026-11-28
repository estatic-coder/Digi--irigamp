#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/guitar_engine.h"
#include "../engine/preset_manager.h"
#include "../audio_backend/audio_io.h"
#include "../audio_backend/midi_input.h"

#ifndef PROJECT_DIR
#define PROJECT_DIR "/home/zeraphynx/Projects/guitar_amp_project"
#endif
#define PRESETS_SAVE_FILE PROJECT_DIR "/presets/user_presets.dat"
#define AUDIO_CONFIG_FILE PROJECT_DIR "/presets/irig_audio_config.conf"

static GuitarEngine g_engine;
static PresetManager g_presets;
static AudioBackend *g_audio_backend = NULL;
static MidiInput *g_midi = NULL;
static AudioConfig g_audio_config;
static InputCalibrationProfile g_cal_profile;
static WebKitWebView *g_web_view = NULL;
static GtkWidget *g_window = NULL;
static guint g_timer_id = 0;

// Hotplug & automatic recovery state
static int g_alc_card_cached = -1;
static bool g_last_mic_plugged = false;
static bool g_last_hp_plugged = false;
static HardwareJackStatus g_last_jack_status = JACK_STATUS_UNKNOWN;
static int g_poll_counter = 0;
static int g_recovery_cooldown = 0;

static const char *g_ir_files[5] = {
    PROJECT_DIR "/ir_profiles/4x12_vintage30_sm57.wav",
    PROJECT_DIR "/ir_profiles/4x12_greenback_r121.wav",
    PROJECT_DIR "/ir_profiles/2x12_ac30_alnico_blue.wav",
    PROJECT_DIR "/ir_profiles/1x12_deluxe_clean.wav",
    PROJECT_DIR "/ir_profiles/4x12_recto_modern_metal.wav"
};

static void on_audio_process(const float *in, float *out_l, float *out_r, int frames, void *user_data) {
    guitar_engine_process_block((GuitarEngine *)user_data, in, out_l, out_r, frames);
}

static void json_escape(const char *src, char *dst, size_t max_len) {
    if (!src || max_len == 0) {
        if (max_len > 0) dst[0] = '\0';
        return;
    }
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 2 < max_len; i++) {
        char c = src[i];
        if (c == '"' || c == '\\') {
            dst[j++] = '\\';
        } else if (c == '\n' || c == '\r') {
            c = ' ';
        }
        dst[j++] = c;
    }
    dst[j] = '\0';
}

static bool extract_json_string(const char *json, const char *key, char *out, size_t out_size) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    const char *end = strchr(p, '"');
    if (!end) return false;
    size_t len = (size_t)(end - p);
    if (len >= out_size) len = out_size - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    return true;
}

static bool extract_json_number(const char *json, const char *key, double *val) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    *val = atof(p);
    return true;
}

static void push_preset_state_to_ui(void) {
    if (!g_web_view || !WEBKIT_IS_WEB_VIEW(g_web_view)) return;

    const Preset *p = &g_engine.current_preset;
    char js[6144];
    int pos = snprintf(js, sizeof(js),
        "if(window.syncPresetState) window.syncPresetState({"
        "preset_idx:%d, name:'%s', model:%d, tube:%d, amp_enabled:%s,"
        "gain:%.2f, bass:%.2f, mid:%.2f, treble:%.2f, presence:%.2f, master:%.2f, volume:%.2f,"
        "input_gain:%.2f, output_master:%.2f,"
        "cab_ir:%d, cab_bypass:%s, cab_name:'%s', amp_pos:%d,"
        "m1_type:%d, m1_axis:%.2f, m1_dist:%.2f, m1_lvl:%.2f, m1_pan:%.2f,"
        "m2_type:%d, m2_axis:%.2f, m2_dist:%.2f, m2_lvl:%.2f, m2_pan:%.2f,"
        "room_mix:%.2f, feedback_guard:%s, hum50:%s, hum60:%s, direct_mon:%s, pedals:[",
        g_presets.current_index, p->name, p->amp.model, p->amp.power_tube, p->amp.enabled ? "true" : "false",
        p->amp.gain, p->amp.bass, p->amp.mid, p->amp.treble,
        p->amp.presence, p->amp.master, p->amp.volume,
        g_engine.input_gain_db, g_engine.master_vol_db,
        p->cabinet_ir_index, p->cabinet_bypass ? "true" : "false",
        g_engine.convolver.current_name, p->amp_chain_pos,
        p->mic_type, p->mic_off_axis, p->mic_distance, p->mic1_level, p->mic1_pan,
        p->mic2_type, p->mic2_off_axis, p->mic2_distance, p->mic2_level, p->mic2_pan,
        p->room_mix, p->feedback_guard ? "true" : "false",
        g_engine.hum_50hz_enabled ? "true" : "false",
        g_engine.hum_60hz_enabled ? "true" : "false",
        g_engine.direct_monitor_enabled ? "true" : "false");

    for (int i = 0; i < EFFECT_COUNT; i++) {
        pos += snprintf(js + pos, sizeof(js) - (size_t)pos,
            "%s{enabled:%s, params:[%.2f,%.2f,%.2f,%.2f,%.2f]}",
            i > 0 ? "," : "",
            p->effects[i].enabled ? "true" : "false",
            p->effects[i].param[0], p->effects[i].param[1],
            p->effects[i].param[2], p->effects[i].param[3], p->effects[i].param[4]);
    }
    pos += snprintf(js + pos, sizeof(js) - (size_t)pos, "], order:[");
    for (int i = 0; i < EFFECT_COUNT; i++) {
        pos += snprintf(js + pos, sizeof(js) - (size_t)pos, "%s%d", i > 0 ? "," : "", p->effect_order[i]);
    }
    snprintf(js + pos, sizeof(js) - (size_t)pos, "]});");

    webkit_web_view_evaluate_javascript(g_web_view, js, -1, NULL, NULL, NULL, NULL, NULL);
}

static void push_hardware_and_devices_to_ui(void) {
    if (!g_web_view || !WEBKIT_IS_WEB_VIEW(g_web_view)) return;

    HardwareAudioDiagnostics diag;
    audio_inspect_hardware_jack(&diag);
    g_alc_card_cached = diag.alc_card_index;
    g_last_mic_plugged = diag.headset_mic_plugged;
    g_last_hp_plugged = diag.headphone_plugged;
    g_last_jack_status = diag.jack_status;

    char msg_esc[512], codec_esc[128], route_esc[128], port_esc[128];
    json_escape(diag.status_message, msg_esc, sizeof(msg_esc));
    json_escape(diag.codec_name, codec_esc, sizeof(codec_esc));
    json_escape(diag.active_input_route, route_esc, sizeof(route_esc));
    json_escape(diag.active_pw_port, port_esc, sizeof(port_esc));

    char hw_js[1280];
    snprintf(hw_js, sizeof(hw_js),
             "if(window.updateHardwareStatus) window.updateHardwareStatus(%d, \"%s\", %s, \"%s\", \"%s\", \"%s\");",
             (int)diag.jack_status, msg_esc,
             diag.headset_mic_plugged ? "true" : "false",
             codec_esc, route_esc, port_esc);
    webkit_web_view_evaluate_javascript(g_web_view, hw_js, -1, NULL, NULL, NULL, NULL, NULL);

    AudioEndpointInfo eps[MAX_ENDPOINTS];
    int n = audio_enumerate_endpoints(eps, MAX_ENDPOINTS);

    bool jack_avail = false;
    for (int i = 0; i < n; i++) {
        if (strcmp(eps[i].id, "built_in_headset_jack") == 0 && eps[i].is_available) {
            jack_avail = true;
            break;
        }
    }

    char dev_js[12288];
    int pos = snprintf(dev_js, sizeof(dev_js), "if(window.syncDevices) window.syncDevices([");
    for (int i = 0; i < n; i++) {
        char id_e[256], name_e[256], p_e[128], ap_e[256];
        json_escape(eps[i].id, id_e, sizeof(id_e));
        json_escape(eps[i].name, name_e, sizeof(name_e));
        json_escape(eps[i].active_port, p_e, sizeof(p_e));
        json_escape(eps[i].available_ports, ap_e, sizeof(ap_e));
        pos += snprintf(dev_js + pos, sizeof(dev_js) - (size_t)pos,
                        "%s{id:\"%s\",name:\"%s\",port:\"%s\",ports:\"%s\",ch:%d,kind:%d,is_input:%s,is_jack:%s}",
                        i > 0 ? "," : "", id_e, name_e, p_e, ap_e,
                        eps[i].channels, (int)eps[i].kind,
                        eps[i].is_input ? "true" : "false",
                        eps[i].is_audio_jack ? "true" : "false");
    }

    char in_e[256], res_in_e[256], act_port_e[128], out_e[256], play_stat_e[512];
    char play_status[256] = "Stopped";
    if (g_audio_backend) {
        audio_get_playback_status(g_audio_backend, play_status, sizeof(play_status));
    }
    json_escape(g_audio_config.use_test_file ? "test_file" : g_audio_config.input_device, in_e, sizeof(in_e));
    const char *res_id = g_audio_backend ? audio_backend_get_active_input_id(g_audio_backend) : g_audio_config.input_device;
    const char *act_port = (g_audio_backend && strlen(audio_backend_get_active_input_port(g_audio_backend)) > 0)
                           ? audio_backend_get_active_input_port(g_audio_backend) : diag.active_pw_port;
    json_escape(res_id, res_in_e, sizeof(res_in_e));
    json_escape(act_port, act_port_e, sizeof(act_port_e));
    json_escape(g_audio_config.output_device, out_e, sizeof(out_e));
    json_escape(play_status, play_stat_e, sizeof(play_stat_e));

    int in_ch = g_audio_backend ? audio_backend_get_input_channels(g_audio_backend) : 2;
    double theo_lat = g_audio_backend ? audio_backend_get_theoretical_latency_ms(g_audio_backend)
                                      : ((double)g_audio_config.buffer_size * 2000.0 / g_audio_config.sample_rate);
    double meas_lat = g_audio_backend ? audio_backend_get_measured_latency_ms(g_audio_backend) : -1.0;

    snprintf(dev_js + pos, sizeof(dev_js) - (size_t)pos,
             "], %d, %d, \"%s\", \"%s\", \"%s\", \"%s\", %u, %d, %d, %.2f, %.2f, %s, %s, %d, \"%s\");",
             (int)g_audio_config.backend_type, (int)g_audio_config.latency_profile,
             in_e, res_in_e, act_port_e, out_e,
             g_audio_config.sample_rate, g_audio_config.buffer_size, in_ch,
             theo_lat, meas_lat,
             g_audio_config.auto_detect_jack ? "true" : "false",
             jack_avail ? "true" : "false",
             (int)g_audio_config.output_port_mode, play_stat_e);

    webkit_web_view_evaluate_javascript(g_web_view, dev_js, -1, NULL, NULL, NULL, NULL, NULL);
}

static void restart_audio_backend(void) {
    if (g_audio_backend) {
        audio_backend_stop(g_audio_backend);
        audio_backend_destroy(g_audio_backend);
        g_audio_backend = NULL;
    }
    g_audio_backend = audio_backend_create(&g_audio_config, on_audio_process, &g_engine);
    if (!audio_backend_start(g_audio_backend)) {
        printf("[Desktop Host] Audio backend start error: %s\n", audio_backend_get_last_error(g_audio_backend));
    } else if (g_cal_profile.hardware_calibrated && g_alc_card_cached >= 0) {
        audio_configure_headset_jack_capture(g_alc_card_cached, &g_cal_profile);
    }
    push_hardware_and_devices_to_ui();
}

// MIDI event marshaled safely onto GTK main loop
typedef struct {
    int type;
    int param1;
    int param2;
} MidiGtkMsg;

static gboolean handle_midi_on_gtk(gpointer data) {
    MidiGtkMsg *m = (MidiGtkMsg *)data;
    if (m->type == 0) {
        if (preset_manager_select(&g_presets, m->param1)) {
            const Preset *p = preset_manager_get_current(&g_presets);
            if (p) {
                const char *ir = (p->cabinet_ir_index >= 0 && p->cabinet_ir_index < 5)
                                 ? g_ir_files[p->cabinet_ir_index] : g_ir_files[0];
                guitar_engine_load_preset(&g_engine, p, ir);
                push_preset_state_to_ui();
            }
        }
    } else if (m->type == 1) {
        if (m->param1 == 1 || m->param1 == 11) {
            EffectParameters ep = g_engine.current_preset.effects[EFFECT_WAH];
            ep.enabled = true;
            ep.param[0] = ((float)m->param2 / 127.0f) * 10.0f;
            guitar_engine_set_effect_params(&g_engine, EFFECT_WAH, &ep);
        } else if (m->param1 == 64 && m->param2 >= 64) {
            looper_trigger_rec_play_overdub(&g_engine.looper);
        }
    }
    g_free(m);
    return G_SOURCE_REMOVE;
}

static void on_midi_event(int type, int ch, int param1, int param2, void *user_data) {
    (void)ch;
    (void)user_data;
    MidiGtkMsg *m = g_new(MidiGtkMsg, 1);
    m->type = type;
    m->param1 = param1;
    m->param2 = param2;
    g_idle_add(handle_midi_on_gtk, m);
}

static void on_script_message(WebKitUserContentManager *ucm, WebKitJavascriptResult *res, gpointer user_data) {
    (void)ucm;
    (void)user_data;
    JSCValue *val = webkit_javascript_result_get_js_value(res);
    char *json_str = jsc_value_to_string(val);
    if (!json_str) return;

    char action[64] = {0};
    extract_json_string(json_str, "action", action, sizeof(action));

    if (strcmp(action, "request_init") == 0 || strcmp(action, "refresh_devices") == 0) {
        push_hardware_and_devices_to_ui();
        push_preset_state_to_ui();
    } else if (strcmp(action, "set_amp_param") == 0) {
        char param_name[32] = {0};
        double v = 5.0;
        if (extract_json_string(json_str, "param", param_name, sizeof(param_name)) &&
            extract_json_number(json_str, "value", &v)) {
            AmpParameters ap = g_engine.current_preset.amp;
            if (strcmp(param_name, "gain") == 0) ap.gain = (float)v;
            else if (strcmp(param_name, "bass") == 0) ap.bass = (float)v;
            else if (strcmp(param_name, "mid") == 0) ap.mid = (float)v;
            else if (strcmp(param_name, "treble") == 0) ap.treble = (float)v;
            else if (strcmp(param_name, "presence") == 0) ap.presence = (float)v;
            else if (strcmp(param_name, "master") == 0) ap.master = (float)v;
            else if (strcmp(param_name, "volume") == 0) ap.volume = (float)v;
            guitar_engine_set_amp_params(&g_engine, &ap);
        }
    } else if (strcmp(action, "set_amp_model") == 0) {
        double m = 0;
        if (extract_json_number(json_str, "model", &m)) {
            AmpParameters ap = g_engine.current_preset.amp;
            ap.model = (AmpModelType)(int)m;
            guitar_engine_set_amp_params(&g_engine, &ap);
        }
    } else if (strcmp(action, "set_power_tube") == 0) {
        double t = 0;
        if (extract_json_number(json_str, "tube", &t)) {
            AmpParameters ap = g_engine.current_preset.amp;
            ap.power_tube = (int)t;
            guitar_engine_set_amp_params(&g_engine, &ap);
        }
    } else if (strcmp(action, "set_amp_bypass") == 0) {
        AmpParameters ap = g_engine.current_preset.amp;
        ap.enabled = (strstr(json_str, "\"enabled\":true") != NULL);
        guitar_engine_set_amp_params(&g_engine, &ap);
    } else if (strcmp(action, "toggle_pedal") == 0) {
        double pid = 0;
        if (extract_json_number(json_str, "pedal", &pid)) {
            int p_id = (int)pid;
            if (p_id >= 0 && p_id < EFFECT_COUNT) {
                EffectParameters ep = g_engine.current_preset.effects[p_id];
                ep.enabled = (strstr(json_str, "\"enabled\":true") != NULL);
                guitar_engine_set_effect_params(&g_engine, (EffectType)p_id, &ep);
            }
        }
    } else if (strcmp(action, "set_pedal_param") == 0) {
        double pid = 0, param_idx = 0, v = 0;
        if (extract_json_number(json_str, "pedal", &pid) &&
            extract_json_number(json_str, "param", &param_idx) &&
            extract_json_number(json_str, "value", &v)) {
            int p_id = (int)pid;
            int k_id = (int)param_idx;
            if (p_id >= 0 && p_id < EFFECT_COUNT && k_id >= 0 && k_id < 8) {
                EffectParameters ep = g_engine.current_preset.effects[p_id];
                ep.param[k_id] = (float)v;
                guitar_engine_set_effect_params(&g_engine, (EffectType)p_id, &ep);
            }
        }
    } else if (strcmp(action, "set_effect_order") == 0) {
        const char *arr = strstr(json_str, "\"order\":[");
        double amp_pos_d = 7.0;
        extract_json_number(json_str, "amp_pos", &amp_pos_d);
        if (arr) {
            arr += 9;
            int ord[EFFECT_COUNT];
            for (int i = 0; i < EFFECT_COUNT; i++) ord[i] = i;
            const char *cur = arr;
            for (int i = 0; i < EFFECT_COUNT && cur && *cur && *cur != ']'; i++) {
                ord[i] = atoi(cur);
                cur = strchr(cur, ',');
                if (cur) cur++;
            }
            guitar_engine_set_effect_order(&g_engine, ord, (int)amp_pos_d);
        }
    } else if (strcmp(action, "select_preset") == 0) {
        double idx_d = 0;
        if (extract_json_number(json_str, "index", &idx_d)) {
            int idx = (int)idx_d;
            if (preset_manager_select(&g_presets, idx)) {
                const Preset *p = preset_manager_get_current(&g_presets);
                if (p) {
                    const char *ir = (p->cabinet_ir_index >= 0 && p->cabinet_ir_index < 5)
                                     ? g_ir_files[p->cabinet_ir_index] : g_ir_files[0];
                    guitar_engine_load_preset(&g_engine, p, ir);
                    push_preset_state_to_ui();
                }
            }
        }
    } else if (strcmp(action, "save_preset") == 0) {
        preset_manager_save_current(&g_presets, &g_engine.current_preset);
        preset_manager_save_to_file(&g_presets, PRESETS_SAVE_FILE);
    } else if (strcmp(action, "export_rig") == 0) {
        GtkWidget *dialog = gtk_file_chooser_dialog_new(
            "Export VOLTARA Preset (.voltara)", GTK_WINDOW(g_window),
            GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_ACCEPT, NULL);
        gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "my_custom_rig.voltara");
        GtkFileFilter *vf = gtk_file_filter_new();
        gtk_file_filter_set_name(vf, "VOLTARA Presets (*.voltara)");
        gtk_file_filter_add_pattern(vf, "*.voltara");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), vf);
        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
            char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
            if (fn) { preset_manager_export_json(&g_engine.current_preset, fn); g_free(fn); }
        }
        gtk_widget_destroy(dialog);
    } else if (strcmp(action, "import_rig") == 0) {
        GtkWidget *dialog = gtk_file_chooser_dialog_new(
            "Import VOLTARA Preset (.voltara / .rig.json)", GTK_WINDOW(g_window),
            GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
        GtkFileFilter *vf = gtk_file_filter_new();
        gtk_file_filter_set_name(vf, "VOLTARA & Legacy Rigs (*.voltara, *.rig.json)");
        gtk_file_filter_add_pattern(vf, "*.voltara");
        gtk_file_filter_add_pattern(vf, "*.rig.json");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), vf);
        GtkFileFilter *af = gtk_file_filter_new();
        gtk_file_filter_set_name(af, "All Files");
        gtk_file_filter_add_pattern(af, "*");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), af);
        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
            char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
            if (fn) {
                Preset tmp = g_engine.current_preset;
                if (preset_manager_import_json(&tmp, fn)) {
                    const char *ir = (tmp.cabinet_ir_index >= 0 && tmp.cabinet_ir_index < 5)
                                     ? g_ir_files[tmp.cabinet_ir_index] : g_ir_files[0];
                    guitar_engine_load_preset(&g_engine, &tmp, ir);
                    push_preset_state_to_ui();
                }
                g_free(fn);
            }
        }
        gtk_widget_destroy(dialog);
    } else if (strcmp(action, "set_cab_ir") == 0) {
        double ir_d = 0;
        if (extract_json_number(json_str, "ir_index", &ir_d)) {
            int ir_idx = (int)ir_d;
            if (ir_idx >= 0 && ir_idx < 5) {
                guitar_engine_set_cabinet(&g_engine, ir_idx, g_ir_files[ir_idx],
                                          g_engine.current_preset.cabinet_bypass);
            }
        }
    } else if (strcmp(action, "set_cab_bypass") == 0) {
        bool bypass = (strstr(json_str, "\"bypass\":true") != NULL);
        guitar_engine_set_cabinet(&g_engine, g_engine.current_preset.cabinet_ir_index, NULL, bypass);
    } else if (strcmp(action, "set_dual_mics") == 0) {
        double m1t=0, m1a=0.25, m1d=0.2, m1l=0.85, m1p=-0.15;
        double m2t=1, m2a=0.55, m2d=0.35, m2l=0.45, m2p=0.2, room=0.18;
        extract_json_number(json_str, "m1_type", &m1t);
        extract_json_number(json_str, "m1_axis", &m1a);
        extract_json_number(json_str, "m1_dist", &m1d);
        extract_json_number(json_str, "m1_lvl",  &m1l);
        extract_json_number(json_str, "m1_pan",  &m1p);
        extract_json_number(json_str, "m2_type", &m2t);
        extract_json_number(json_str, "m2_axis", &m2a);
        extract_json_number(json_str, "m2_dist", &m2d);
        extract_json_number(json_str, "m2_lvl",  &m2l);
        extract_json_number(json_str, "m2_pan",  &m2p);
        extract_json_number(json_str, "room_mix",&room);
        guitar_engine_set_dual_mics(&g_engine, (int)m1t, (float)m1a, (float)m1d, (float)m1l, (float)m1p,
                                    (int)m2t, (float)m2a, (float)m2d, (float)m2l, (float)m2p, (float)room);
    } else if (strcmp(action, "set_feedback_guard") == 0) {
        bool en = (strstr(json_str, "\"enabled\":true") != NULL);
        guitar_engine_set_feedback_guard(&g_engine, en);
    } else if (strcmp(action, "set_hum_reduction") == 0) {
        bool h50 = (strstr(json_str, "\"hz50\":true") != NULL);
        bool h60 = (strstr(json_str, "\"hz60\":true") != NULL);
        guitar_engine_set_hum_reduction(&g_engine, h50, h60);
    } else if (strcmp(action, "set_direct_monitor") == 0) {
        bool en = (strstr(json_str, "\"enabled\":true") != NULL);
        double gain = 0.45;
        extract_json_number(json_str, "gain", &gain);
        guitar_engine_set_direct_monitor(&g_engine, en, (float)gain);
    } else if (strcmp(action, "browse_custom_ir") == 0) {
        GtkWidget *dialog = gtk_file_chooser_dialog_new(
            "Select Cabinet Impulse Response (.wav)", GTK_WINDOW(g_window),
            GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
        GtkFileFilter *filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, "WAV Impulse Responses (*.wav)");
        gtk_file_filter_add_pattern(filter, "*.wav");
        gtk_file_filter_add_pattern(filter, "*.WAV");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);

        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
            char *fname = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
            if (fname) {
                guitar_engine_set_cabinet(&g_engine, -1, fname, false);
                g_free(fname);
                push_preset_state_to_ui();
            }
        }
        gtk_widget_destroy(dialog);
    } else if (strcmp(action, "looper_action") == 0) {
        char cmd[32] = {0};
        extract_json_string(json_str, "cmd", cmd, sizeof(cmd));
        if (strcmp(cmd, "rec_play") == 0) looper_trigger_rec_play_overdub(&g_engine.looper);
        else if (strcmp(cmd, "stop") == 0) looper_stop(&g_engine.looper);
        else if (strcmp(cmd, "undo") == 0) looper_undo(&g_engine.looper);
        else if (strcmp(cmd, "clear") == 0) looper_clear(&g_engine.looper);
        else if (strcmp(cmd, "level") == 0) {
            double lv = 0.85;
            if (extract_json_number(json_str, "value", &lv)) looper_set_level(&g_engine.looper, (float)lv);
        }
    } else if (strcmp(action, "backing_action") == 0) {
        char cmd[32] = {0};
        extract_json_string(json_str, "cmd", cmd, sizeof(cmd));
        if (strcmp(cmd, "load") == 0) {
            GtkWidget *dialog = gtk_file_chooser_dialog_new(
                "Load Backing Track (.wav)", GTK_WINDOW(g_window),
                GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
            if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
                char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
                if (fn) {
                    if (backing_player_load_wav(&g_engine.backing_player, fn)) {
                        backing_player_set_playing(&g_engine.backing_player, true);
                    }
                    g_free(fn);
                }
            }
            gtk_widget_destroy(dialog);
        } else if (strcmp(cmd, "play_pause") == 0) {
            backing_player_set_playing(&g_engine.backing_player, !g_engine.backing_player.playing);
        } else if (strcmp(cmd, "restart") == 0) {
            backing_player_seek(&g_engine.backing_player, 0.0f);
        } else if (strcmp(cmd, "seek") == 0) {
            double pos = 0.0;
            if (extract_json_number(json_str, "value", &pos)) backing_player_seek(&g_engine.backing_player, (float)pos);
        } else if (strcmp(cmd, "params") == 0) {
            double g = 0.75, sp = 1.0;
            bool lp = (strstr(json_str, "\"loop\":true") != NULL);
            extract_json_number(json_str, "gain", &g);
            extract_json_number(json_str, "speed", &sp);
            backing_player_set_params(&g_engine.backing_player, (float)g, (float)sp, lp);
        }
    } else if (strcmp(action, "set_audio_config") == 0) {
        double b_d = 0, prof_d = (double)LATENCY_PROFILE_LOW, buf_d = 128, rate_d = 48000, port_d = (double)g_audio_config.output_port_mode;
        char in_dev[128] = "default";
        char out_dev[128] = "default";
        extract_json_number(json_str, "backend", &b_d);
        extract_json_number(json_str, "latency_profile", &prof_d);
        extract_json_number(json_str, "buffer_size", &buf_d);
        extract_json_number(json_str, "sample_rate", &rate_d);
        extract_json_number(json_str, "output_port", &port_d);
        extract_json_string(json_str, "input_device", in_dev, sizeof(in_dev));
        extract_json_string(json_str, "output_device", out_dev, sizeof(out_dev));

        g_audio_config.auto_detect_jack = (strstr(json_str, "\"auto_detect\":true") != NULL);
        g_audio_config.output_port_mode = (PlaybackPortMode)(int)port_d;

        if (strcmp(in_dev, "test_file") == 0) {
            g_audio_config.use_test_file = true;
            snprintf(g_audio_config.test_file_path, sizeof(g_audio_config.test_file_path),
                     "%s/test_recordings/simulated_passive_pickup.wav", PROJECT_DIR);
        } else {
            g_audio_config.use_test_file = false;
            snprintf(g_audio_config.input_device, sizeof(g_audio_config.input_device), "%s", in_dev);
        }
        snprintf(g_audio_config.output_device, sizeof(g_audio_config.output_device), "%s", out_dev);
        g_audio_config.backend_type = (strncmp(in_dev, "hw:", 3) == 0 || strncmp(out_dev, "hw:", 3) == 0)
                                      ? BACKEND_ALSA_DIRECT : (AudioBackendType)(int)b_d;
        g_audio_config.latency_profile = (LatencyProfile)(int)prof_d;
        g_audio_config.buffer_size = audio_buffer_size_for_profile(g_audio_config.latency_profile, (int)buf_d);
        g_audio_config.sample_rate = (uint32_t)rate_d;

        audio_save_calibration_profile(AUDIO_CONFIG_FILE, &g_cal_profile, &g_audio_config);
        restart_audio_backend();
    } else if (strcmp(action, "select_headset_jack") == 0) {
        HardwareAudioDiagnostics diag;
        audio_inspect_hardware_jack(&diag);
        if (diag.jack_status != JACK_STATUS_CORB_WEDGED) {
            g_audio_config.use_test_file = false;
            g_audio_config.backend_type = BACKEND_PIPEWIRE;
            snprintf(g_audio_config.input_device, sizeof(g_audio_config.input_device), "built_in_headset_jack");
            audio_ensure_pipewire_analog_jack_route();
            audio_configure_headset_jack_capture(diag.alc_card_index,
                                                 g_cal_profile.hardware_calibrated ? &g_cal_profile : NULL);
            audio_save_calibration_profile(AUDIO_CONFIG_FILE, &g_cal_profile, &g_audio_config);
            restart_audio_backend();
        } else {
            push_hardware_and_devices_to_ui();
        }
    } else if (strcmp(action, "set_input_gain") == 0) {
        double v = 0;
        if (extract_json_number(json_str, "value", &v)) guitar_engine_set_input_gain(&g_engine, (float)v);
    } else if (strcmp(action, "set_master_vol") == 0) {
        double v = 0;
        if (extract_json_number(json_str, "value", &v)) guitar_engine_set_master_volume(&g_engine, (float)v);
    } else if (strcmp(action, "calibrate_noise_gate") == 0) {
        guitar_engine_calibrate_noise_gate(&g_engine);
        push_preset_state_to_ui();
    } else if (strcmp(action, "start_cal_noise") == 0) {
        guitar_engine_cal_start_noise(&g_engine);
    } else if (strcmp(action, "start_cal_play") == 0) {
        guitar_engine_cal_start_play(&g_engine);
    } else if (strcmp(action, "cancel_calibration") == 0) {
        atomic_store(&g_engine.cal_phase, CAL_PHASE_IDLE);
    } else if (strcmp(action, "finish_calibration") == 0) {
        HardwareAudioDiagnostics diag;
        audio_inspect_hardware_jack(&diag);
        float noise_db = -96.0f, play_peak_db = -96.0f, play_rms_db = -96.0f, dc = 0.0f, rec_trim = 0.0f;
        bool clipped = false, sig_present = false;
        int rec_step = (int)diag.capture_vol_cur;

        guitar_engine_cal_finish(&g_engine,
                                 diag.alc_card_index >= 0 ? (int)diag.capture_vol_cur : -1,
                                 diag.alc_card_index >= 0 ? (int)diag.capture_vol_max : 0,
                                 &noise_db, &play_peak_db, &play_rms_db, &dc,
                                 &clipped, &sig_present, &rec_step, &rec_trim);

        bool applied = false;
        if (sig_present && diag.alc_card_index >= 0 && diag.jack_status != JACK_STATUS_CORB_WEDGED) {
            applied = audio_apply_capture_gain_step(diag.alc_card_index, rec_step, 0.0f);
            g_cal_profile.hardware_calibrated = true;
            g_cal_profile.capture_vol_step = rec_step;
            g_cal_profile.mic_boost_step = 0;
            g_cal_profile.recommended_in_gain_db = rec_trim;
            g_cal_profile.noise_floor_db = noise_db;
            g_cal_profile.peak_db = play_peak_db;
            g_cal_profile.rms_db = play_rms_db;
            g_cal_profile.dc_offset = dc;
            g_cal_profile.clipping_detected = clipped;
            g_cal_profile.signal_present = true;

            guitar_engine_set_input_gain(&g_engine, rec_trim);
            audio_save_calibration_profile(AUDIO_CONFIG_FILE, &g_cal_profile, &g_audio_config);
        }

        if (g_web_view && WEBKIT_IS_WEB_VIEW(g_web_view)) {
            char cal_js[512];
            snprintf(cal_js, sizeof(cal_js),
                     "if(window.onCalibrationResult) window.onCalibrationResult({"
                     "noise_db:%.1f,peak_db:%.1f,rms_db:%.1f,dc_offset:%.4f,"
                     "clipped:%s,signal_present:%s,rec_step:%d,rec_trim_db:%.1f,applied:%s});",
                     noise_db, play_peak_db, play_rms_db, dc,
                     clipped ? "true" : "false", sig_present ? "true" : "false",
                     rec_step, rec_trim, applied ? "true" : "false");
            webkit_web_view_evaluate_javascript(g_web_view, cal_js, -1, NULL, NULL, NULL, NULL, NULL);
        }
        push_preset_state_to_ui();
        push_hardware_and_devices_to_ui();
    } else if (strcmp(action, "test_input") == 0) {
        guitar_engine_start_test_input(&g_engine);
    } else if (strcmp(action, "test_output") == 0) {
        HardwareAudioDiagnostics diag;
        audio_inspect_hardware_jack(&diag);
        audio_ensure_pipewire_playback_route(g_audio_config.output_device, g_audio_config.output_port_mode, diag.headphone_plugged);
        guitar_engine_start_test_output(&g_engine);
        char play_status[256] = {0};
        audio_get_playback_status(g_audio_backend, play_status, sizeof(play_status));
        if (g_web_view && WEBKIT_IS_WEB_VIEW(g_web_view)) {
            char msg_esc[512];
            json_escape(play_status, msg_esc, sizeof(msg_esc));
            char js[640];
            snprintf(js, sizeof(js),
                     "if(window.onLoopbackResult) window.onLoopbackResult(0, \"Playing 1.5s test chime -> %s\");",
                     msg_esc);
            webkit_web_view_evaluate_javascript(g_web_view, js, -1, NULL, NULL, NULL, NULL, NULL);
        }
        push_hardware_and_devices_to_ui();
    } else if (strcmp(action, "test_loopback_latency") == 0) {
        char msg[256] = {0};
        double ms = audio_measure_loopback_latency_ms(g_audio_backend, msg, sizeof(msg));
        if (g_web_view && WEBKIT_IS_WEB_VIEW(g_web_view)) {
            char msg_esc[512];
            json_escape(msg, msg_esc, sizeof(msg_esc));
            char lb_js[640];
            snprintf(lb_js, sizeof(lb_js),
                     "if(window.onLoopbackResult) window.onLoopbackResult(%.2f, \"%s\");", ms, msg_esc);
            webkit_web_view_evaluate_javascript(g_web_view, lb_js, -1, NULL, NULL, NULL, NULL, NULL);
        }
        push_hardware_and_devices_to_ui();
    } else if (strcmp(action, "toggle_recording") == 0) {
        bool en = (strstr(json_str, "\"enable\":true") != NULL);
        bool dry = (strstr(json_str, "\"dry_di\":true") != NULL);
        g_engine.record_dry_di = dry;
        if (en) {
            recorder_start(&g_engine.recorder, dry ? "/tmp/guitar_dry_di.wav" : "/tmp/guitar_amp_recording.wav");
        } else {
            recorder_stop(&g_engine.recorder);
        }
    } else if (strcmp(action, "set_metronome") == 0) {
        double bpm_d = 120, beats_d = 4;
        bool en = (strstr(json_str, "\"enabled\":true") != NULL);
        extract_json_number(json_str, "bpm", &bpm_d);
        extract_json_number(json_str, "beats", &beats_d);
        metronome_set(&g_engine.metronome, (int)bpm_d, (int)beats_d, en);
    }

    g_free(json_str);
}

static gboolean on_telemetry_timer(gpointer user_data) {
    (void)user_data;
    if (!g_web_view || !WEBKIT_IS_WEB_VIEW(g_web_view)) {
        g_timer_id = 0;
        return G_SOURCE_REMOVE;
    }

    // Fast non-blocking jack hotplug & stream recovery poll every ~500ms
    if ((++g_poll_counter % 15) == 0) {
        bool hp_now = false, mic_now = false;
        HardwareJackStatus st_now = JACK_STATUS_UNKNOWN;
        if (audio_poll_jack_state_fast(g_alc_card_cached, &hp_now, &mic_now, &st_now)) {
            if (mic_now != g_last_mic_plugged || hp_now != g_last_hp_plugged || st_now != g_last_jack_status) {
                if (hp_now != g_last_hp_plugged && g_audio_config.output_port_mode == PLAYBACK_PORT_AUTO) {
                    audio_ensure_pipewire_playback_route(g_audio_config.output_device, PLAYBACK_PORT_AUTO, hp_now);
                }
                if (mic_now && !g_last_mic_plugged && g_audio_config.auto_detect_jack) {
                    snprintf(g_audio_config.input_device, sizeof(g_audio_config.input_device), "built_in_headset_jack");
                    g_audio_config.use_test_file = false;
                    audio_ensure_pipewire_analog_jack_route();
                    restart_audio_backend();
                } else {
                    push_hardware_and_devices_to_ui();
                }
            }
        }
    }

    if (g_recovery_cooldown > 0) g_recovery_cooldown--;
    if (g_audio_backend && audio_backend_needs_recovery(g_audio_backend) && g_recovery_cooldown == 0) {
        g_recovery_cooldown = 60; // ~2 second backoff
        printf("[Desktop Host] Audio stream error detected — attempting automatic recovery...\n");
        restart_audio_backend();
    }

    int xruns = g_audio_backend ? audio_backend_get_xrun_count(g_audio_backend) : 0;
    double theo_lat = g_audio_backend ? audio_backend_get_theoretical_latency_ms(g_audio_backend) : 0.0;
    double meas_lat = g_audio_backend ? audio_backend_get_measured_latency_ms(g_audio_backend) : -1.0;
    double cb_avg_us = g_audio_backend ? audio_backend_get_callback_avg_us(g_audio_backend) : 0.0;
    double cb_max_us = g_audio_backend ? audio_backend_get_callback_max_us(g_audio_backend) : 0.0;
    int in_ch = g_audio_backend ? audio_backend_get_input_channels(g_audio_backend) : 0;
    bool running = g_audio_backend ? audio_backend_is_running(g_audio_backend) : false;
    int test_st = atomic_load_explicit(&g_engine.test_input_state, memory_order_relaxed);
    double display_lat = (meas_lat > 0.0) ? meas_lat : theo_lat;

    double rec_secs = g_engine.recorder.sample_rate > 0
                      ? (double)g_engine.recorder.total_samples / g_engine.recorder.sample_rate
                      : 0.0;

    char trk_esc[256];
    json_escape(g_engine.backing_player.track_name, trk_esc, sizeof(trk_esc));

    char script[3072];
    int pos = snprintf(script, sizeof(script),
             "if (window.updateTelemetry) window.updateTelemetry(%.1f, %.1f, %s, %s, '%s', %d, %.1f, %.1f, %s, %d, %.2f, %s, %.1f, %d, %.3f, %.1f, %s, %.3f, %.1f, \"%s\", [",
             g_engine.in_peak_db, g_engine.out_peak_db,
             g_engine.in_clipping ? "true" : "false",
             g_engine.out_clipping ? "true" : "false",
             g_engine.tuner.note_name,
             g_engine.tuner.octave,
             g_engine.tuner.detected_freq,
             g_engine.tuner.cents_deviation,
             g_engine.tuner.is_in_tune ? "true" : "false",
             xruns, display_lat,
             g_engine.recorder.is_recording ? "true" : "false",
             rec_secs,
             (int)g_engine.looper.state,
             looper_get_progress(&g_engine.looper),
             looper_get_duration_sec(&g_engine.looper),
             g_engine.backing_player.playing ? "true" : "false",
             backing_player_get_progress(&g_engine.backing_player),
             backing_player_get_duration_sec(&g_engine.backing_player),
             trk_esc);

    for (int i = 0; i < SCOPE_WAVEFORM_POINTS; i++) {
        pos += snprintf(script + pos, sizeof(script) - (size_t)pos,
                        "%s%.3f", i > 0 ? "," : "", g_engine.scope_waveform[i]);
    }
    snprintf(script + pos, sizeof(script) - (size_t)pos,
             "]); if(window.updateAudioTelemetry) window.updateAudioTelemetry(%.1f, %.1f, %.4f, %s, %s, %d, %.2f, %.2f, %.1f, %.1f, %d, %d, %.1f, %.1f, %s);",
             g_engine.in_peak_db, g_engine.in_rms_db, g_engine.in_dc_offset,
             g_engine.in_clipping ? "true" : "false",
             g_engine.signal_present ? "true" : "false",
             xruns, theo_lat, meas_lat, cb_avg_us, cb_max_us, in_ch,
             test_st, g_engine.test_peak_db, g_engine.test_rms_db,
             running ? "true" : "false");

    webkit_web_view_evaluate_javascript(g_web_view, script, -1, NULL, NULL, NULL, NULL, NULL);
    return TRUE;
}

static void on_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    if (g_timer_id > 0) {
        g_source_remove(g_timer_id);
        g_timer_id = 0;
    }
    g_web_view = NULL;
    gtk_main_quit();
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", TRUE, NULL);

    float sample_rate = 48000.0f;
    int buffer_size = 64;

    generate_bundled_irs(PROJECT_DIR "/ir_profiles", sample_rate);

    guitar_engine_init(&g_engine, sample_rate, buffer_size);
    preset_manager_init(&g_presets);
    preset_manager_load_from_file(&g_presets, PRESETS_SAVE_FILE);

    const Preset *p = preset_manager_get_current(&g_presets);
    if (p) {
        const char *ir = (p->cabinet_ir_index >= 0 && p->cabinet_ir_index < 5)
                         ? g_ir_files[p->cabinet_ir_index] : g_ir_files[3];
        guitar_engine_load_preset(&g_engine, p, ir);
    }

    memset(&g_audio_config, 0, sizeof(g_audio_config));
    memset(&g_cal_profile, 0, sizeof(g_cal_profile));
    g_audio_config.backend_type = BACKEND_PIPEWIRE;
    g_audio_config.latency_profile = LATENCY_PROFILE_ULTRA;
    snprintf(g_audio_config.input_device, sizeof(g_audio_config.input_device), "built_in_headset_jack");
    snprintf(g_audio_config.output_device, sizeof(g_audio_config.output_device), "default");
    g_audio_config.sample_rate = (uint32_t)sample_rate;
    g_audio_config.buffer_size = buffer_size;
    g_audio_config.auto_detect_jack = true;
    g_audio_config.use_test_file = false;

    audio_load_calibration_profile(AUDIO_CONFIG_FILE, &g_cal_profile, &g_audio_config);
    g_audio_config.buffer_size = audio_buffer_size_for_profile(g_audio_config.latency_profile, g_audio_config.buffer_size);

    HardwareAudioDiagnostics startup_diag;
    audio_inspect_hardware_jack(&startup_diag);
    g_alc_card_cached = startup_diag.alc_card_index;

    if (g_cal_profile.hardware_calibrated) {
        if (startup_diag.alc_card_index >= 0 && startup_diag.jack_status != JACK_STATUS_CORB_WEDGED) {
            audio_configure_headset_jack_capture(startup_diag.alc_card_index, &g_cal_profile);
        }
        guitar_engine_set_input_gain(&g_engine, g_cal_profile.recommended_in_gain_db);
    }

    AudioEndpointInfo eps[MAX_ENDPOINTS];
    int n_ep = audio_enumerate_endpoints(eps, MAX_ENDPOINTS);
    bool got_jack = false;
    for (int i = 0; i < n_ep; i++) {
        if (eps[i].is_input && strcmp(eps[i].id, "built_in_headset_jack") == 0 && eps[i].is_available) {
            got_jack = true;
        }
    }
    if (!got_jack && strcmp(g_audio_config.input_device, "built_in_headset_jack") == 0) {
        snprintf(g_audio_config.input_device, sizeof(g_audio_config.input_device), "default");
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--test-file") == 0 && i + 1 < argc) {
            g_audio_config.use_test_file = true;
            snprintf(g_audio_config.test_file_path, sizeof(g_audio_config.test_file_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            snprintf(g_audio_config.input_device, sizeof(g_audio_config.input_device), "%s", argv[++i]);
            if (strncmp(g_audio_config.input_device, "hw:", 3) == 0) g_audio_config.backend_type = BACKEND_ALSA_DIRECT;
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            snprintf(g_audio_config.output_device, sizeof(g_audio_config.output_device), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--buffer") == 0 && i + 1 < argc) {
            g_audio_config.latency_profile = LATENCY_PROFILE_CUSTOM;
            g_audio_config.buffer_size = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--backend") == 0 && i + 1 < argc) {
            g_audio_config.backend_type = (strcmp(argv[i], "alsa") == 0) ? BACKEND_ALSA_DIRECT : BACKEND_PIPEWIRE;
        }
    }

    g_audio_backend = audio_backend_create(&g_audio_config, on_audio_process, &g_engine);
    audio_backend_start(g_audio_backend);
    g_midi = midi_input_start(on_midi_event, NULL);

    g_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(g_window), "VOLTARA Studio — Shape Your Sound.");
    gtk_window_set_default_size(GTK_WINDOW(g_window), 1440, 900);
    gtk_window_maximize(GTK_WINDOW(g_window));
    g_signal_connect(g_window, "destroy", G_CALLBACK(on_window_destroy), NULL);

    WebKitUserContentManager *ucm = webkit_user_content_manager_new();
    webkit_user_content_manager_register_script_message_handler(ucm, "ampBridge");
    g_signal_connect(ucm, "script-message-received::ampBridge", G_CALLBACK(on_script_message), NULL);

    g_web_view = WEBKIT_WEB_VIEW(webkit_web_view_new_with_user_content_manager(ucm));
    GdkRGBA bg_dark = {0.043, 0.047, 0.059, 1.0};
    webkit_web_view_set_background_color(g_web_view, &bg_dark);
    gtk_container_add(GTK_CONTAINER(g_window), GTK_WIDGET(g_web_view));

    webkit_web_view_load_uri(g_web_view, "file://" PROJECT_DIR "/ui/index.html");

    g_timer_id = g_timeout_add(33, on_telemetry_timer, NULL);

    gtk_widget_show_all(g_window);
    gtk_main();

    if (g_midi) { midi_input_stop(g_midi); g_midi = NULL; }
    if (g_audio_backend) {
        audio_backend_stop(g_audio_backend);
        audio_backend_destroy(g_audio_backend);
        g_audio_backend = NULL;
    }
    guitar_engine_cleanup(&g_engine);
    return 0;
}
