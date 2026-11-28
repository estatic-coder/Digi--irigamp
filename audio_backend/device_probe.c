#define _GNU_SOURCE
#include "audio_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <alsa/asoundlib.h>

#ifndef PROJECT_DIR
#define PROJECT_DIR "/home/zeraphynx/Projects/guitar_amp_project"
#endif

struct hda_verb_ioctl_req {
    uint32_t verb;
    uint32_t res;
};
#define HDA_IOCTL_VERB_WRITE _IOWR('H', 0x11, struct hda_verb_ioctl_req)

typedef struct {
    bool present;
    bool is_alc294;
    bool invalid_subtree;
    bool pin19_vref_capable;
    bool mux22_has_19;
    bool mux22_active_19;
    char codec_name[64];
} CodecAuditState;

static void trim_trailing(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == ' ' || s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
}

static int find_alc294_card_index(void) {
    for (int card = 0; card < 8; card++) {
        char path[64];
        snprintf(path, sizeof(path), "/proc/asound/card%d/codec#0", card);
        FILE *f = fopen(path, "r");
        if (!f) continue;

        char line[256];
        bool match = false;
        for (int i = 0; i < 16 && fgets(line, sizeof(line), f); i++) {
            if (strstr(line, "ALC294") || strstr(line, "0x10ec0294") || strstr(line, "Realtek ALC")) {
                match = true;
                break;
            }
        }
        fclose(f);
        if (match) return card;
    }
    return -1;
}

static void inspect_codec_node_state(int card_index, CodecAuditState *out) {
    memset(out, 0, sizeof(*out));
    snprintf(out->codec_name, sizeof(out->codec_name), "Unavailable");
    if (card_index < 0) return;

    char path[64];
    snprintf(path, sizeof(path), "/proc/asound/card%d/codec#0", card_index);
    FILE *f = fopen(path, "r");
    if (!f) return;

    out->present = true;
    char line[512];
    int cur_node = -1;

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "Codec:", 6) == 0) {
            const char *val = line + 6;
            while (*val == ' ' || *val == '\t') val++;
            snprintf(out->codec_name, sizeof(out->codec_name), "%.63s", val);
            trim_trailing(out->codec_name);
        }
        if (strstr(line, "ALC294") || strstr(line, "0x10ec0294")) {
            out->is_alc294 = true;
        }
        if (strstr(line, "Invalid AFG subtree")) {
            out->invalid_subtree = true;
        }
        if (strncmp(line, "Node 0x", 7) == 0) {
            sscanf(line, "Node 0x%x", &cur_node);
        }
        if (cur_node == 0x19 &&
            (strstr(line, "Mic Boost Volume") || strstr(line, "VREF_80") ||
             strstr(line, "0x03a11020") || strstr(line, "Pin-ctls:"))) {
            if (strstr(line, "0x03a11020") || strstr(line, "VREF_80") || strstr(line, "Mic Boost Volume")) {
                out->pin19_vref_capable = true;
            }
        }
        if (cur_node == 0x22 && strstr(line, "0x19")) {
            out->mux22_has_19 = true;
            if (strstr(line, "0x19*")) {
                out->mux22_active_19 = true;
            }
        }
    }
    fclose(f);
}

static void send_hda_verb(int fd, uint32_t nid, uint32_t verb, uint32_t param) {
    if (fd < 0) return;
    struct hda_verb_ioctl_req req;
    req.verb = ((nid & 0xffu) << 20) | ((verb & 0xfffu) << 8) | (param & 0xffffu);
    req.res = 0;
    ioctl(fd, HDA_IOCTL_VERB_WRITE, &req);
}

/*
 * Only invoked AFTER verifying:
 * 1) Codec is Realtek ALC294 and AFG subtree is valid
 * 2) Pin 0x19 supports headset mic + VREF_80
 * 3) Node 0x22 includes 0x19 in its mux list AND standard ALSA/PipeWire controls
 *    did not already select 0x19*
 * Requires no root prompt during normal operation (uses audio group rw or setgid helper if present).
 */
static bool try_verified_alc294_mux_fallback(int card_index, const CodecAuditState *audit) {
    if (card_index < 0 || !audit->present || !audit->is_alc294 || audit->invalid_subtree) return false;
    if (!audit->pin19_vref_capable || !audit->mux22_has_19 || audit->mux22_active_19) return false;

    char hda_path[64];
    snprintf(hda_path, sizeof(hda_path), "/dev/snd/hwC%dD0", card_index);

    int fd = open(hda_path, O_RDWR);
    if (fd >= 0) {
        send_hda_verb(fd, 0x22, 0x701, 0x00); // Verified Node 0x22 mux -> idx 0 (0x19 3.5mm jack)
        send_hda_verb(fd, 0x19, 0x707, 0x24); // Verified Node 0x19 -> IN | VREF_80
        close(fd);
        return true;
    }

    char helper_bin[256];
    snprintf(helper_bin, sizeof(helper_bin), "%s/tools/hda_verb_helper", PROJECT_DIR);
    if (access(helper_bin, X_OK) == 0) {
        char cmd[1024];
        snprintf(cmd, sizeof(cmd),
                 "\"%s\" %s 0x22 0x701 0x00 >/dev/null 2>&1 && "
                 "\"%s\" %s 0x19 0x707 0x24 >/dev/null 2>&1",
                 helper_bin, hda_path, helper_bin, hda_path);
        return (system(cmd) == 0);
    }
    return false;
}

/* ============================================================================
 * Standard ALSA Mixer Helpers
 * ============================================================================ */

static bool alsa_set_int_both(snd_ctl_t *ctl, const char *name, long val_to_set, bool only_if_zero, long *out_cur, long *out_max) {
    snd_ctl_elem_id_t *id;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *val;
    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&val);

    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, name);
    snd_ctl_elem_info_set_id(info, id);
    if (snd_ctl_elem_info(ctl, info) < 0) return false;

    unsigned int chs = snd_ctl_elem_info_get_count(info);
    long vmin = snd_ctl_elem_info_get_min(info);
    long vmax = snd_ctl_elem_info_get_max(info);
    if (out_max) *out_max = vmax;

    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) < 0) return false;

    long cur0 = snd_ctl_elem_value_get_integer(val, 0);
    if (out_cur) *out_cur = cur0;

    if (only_if_zero && cur0 > 0) return true;

    long clamped = val_to_set;
    if (clamped < vmin) clamped = vmin;
    if (clamped > vmax) clamped = vmax;

    for (unsigned int c = 0; c < chs; c++) {
        snd_ctl_elem_value_set_integer(val, c, clamped);
    }
    return snd_ctl_elem_write(ctl, val) >= 0;
}

static bool alsa_ensure_min_volume(snd_ctl_t *ctl, const char *name, int min_pct, int target_pct) {
    snd_ctl_elem_id_t *id;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *val;
    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&val);

    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, name);
    snd_ctl_elem_info_set_id(info, id);
    if (snd_ctl_elem_info(ctl, info) < 0) return false;

    unsigned int chs = snd_ctl_elem_info_get_count(info);
    long vmin = snd_ctl_elem_info_get_min(info);
    long vmax = snd_ctl_elem_info_get_max(info);
    if (vmax <= vmin) return false;

    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) < 0) return false;

    long min_step = vmin + ((vmax - vmin) * min_pct) / 100;
    long cur0 = snd_ctl_elem_value_get_integer(val, 0);
    if (cur0 >= min_step) return true;

    long tgt = vmin + ((vmax - vmin) * target_pct) / 100;
    if (tgt < vmin) tgt = vmin;
    if (tgt > vmax) tgt = vmax;
    for (unsigned int c = 0; c < chs; c++) {
        snd_ctl_elem_value_set_integer(val, c, tgt);
    }
    return snd_ctl_elem_write(ctl, val) >= 0;
}

static bool alsa_set_bool_all(snd_ctl_t *ctl, const char *name, bool state) {
    snd_ctl_elem_id_t *id;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *val;
    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&val);

    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, name);
    snd_ctl_elem_info_set_id(info, id);
    if (snd_ctl_elem_info(ctl, info) < 0) return false;

    unsigned int chs = snd_ctl_elem_info_get_count(info);
    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) < 0) return false;

    for (unsigned int c = 0; c < chs; c++) {
        snd_ctl_elem_value_set_boolean(val, c, state ? 1 : 0);
    }
    return snd_ctl_elem_write(ctl, val) >= 0;
}

static bool alsa_set_enum_matching(snd_ctl_t *ctl, const char *name, const char **candidates, int num_candidates) {
    snd_ctl_elem_id_t *id;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *val;
    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&val);

    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, name);
    snd_ctl_elem_info_set_id(info, id);
    if (snd_ctl_elem_info(ctl, info) < 0) return false;
    if (snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_ENUMERATED) return false;

    unsigned int items = snd_ctl_elem_info_get_items(info);
    int chosen = -1;
    for (int ci = 0; ci < num_candidates && chosen < 0; ci++) {
        for (unsigned int i = 0; i < items; i++) {
            snd_ctl_elem_info_set_item(info, i);
            if (snd_ctl_elem_info(ctl, info) >= 0) {
                const char *iname = snd_ctl_elem_info_get_item_name(info);
                if (iname && strcasestr(iname, candidates[ci]) != NULL) {
                    chosen = (int)i;
                    break;
                }
            }
        }
    }
    if (chosen < 0) return false;

    snd_ctl_elem_value_set_id(val, id);
    if (snd_ctl_elem_read(ctl, val) < 0) return false;
    unsigned int chs = snd_ctl_elem_info_get_count(info);
    for (unsigned int c = 0; c < chs; c++) {
        snd_ctl_elem_value_set_enumerated(val, c, (unsigned int)chosen);
    }
    return snd_ctl_elem_write(ctl, val) >= 0;
}

/* ============================================================================
 * PipeWire / PulseAudio Compatibility Layer Query (pactl + pw-cli fallback)
 * ============================================================================ */

static void commit_pactl_endpoint(AudioEndpointInfo *endpoints, int *count, int max_count,
                                  const AudioEndpointInfo *cur_in, bool is_input, bool is_monitor) {
    if (*count >= max_count || strlen(cur_in->id) == 0) return;
    if (is_input && is_monitor) return; // Never expose sink monitor as guitar input (prevents feedback loops)

    AudioEndpointInfo cur = *cur_in;
    cur.is_input = is_input;
    cur.is_pipewire = true;
    cur.is_available = true;
    if (cur.channels <= 0) cur.channels = 2;

    if (is_input) {
        if (strstr(cur.id, "bluez_input")) {
            cur.kind = CAPTURE_DEV_BLUETOOTH;
        } else if (strstr(cur.id, "usb-")) {
            cur.kind = CAPTURE_DEV_USB_MIC;
        } else if (strstr(cur.id, "alsa_input.pci")) {
            cur.is_audio_jack = true;
            cur.kind = strstr(cur.active_port, "internal-mic") ? CAPTURE_DEV_INTERNAL_MIC : CAPTURE_DEV_HEADSET_MIC;
        } else {
            cur.kind = CAPTURE_DEV_UNKNOWN;
        }
    } else {
        cur.is_audio_jack = (strstr(cur.id, "alsa_output.pci") != NULL);
    }

    if (strlen(cur.name) == 0) {
        snprintf(cur.name, sizeof(cur.name), "%s", cur.id);
    } else {
        char decorated[128];
        if (is_input && cur.kind == CAPTURE_DEV_USB_MIC) {
            snprintf(decorated, sizeof(decorated), "%.118s [USB]", cur.name);
        } else if (is_input && cur.kind == CAPTURE_DEV_BLUETOOTH) {
            snprintf(decorated, sizeof(decorated), "%.112s [Bluetooth]", cur.name);
        } else if (is_input && cur.is_audio_jack) {
            snprintf(decorated, sizeof(decorated), "%.84s [%.32s]",
                     cur.name,
                     strstr(cur.active_port, "internal") ? "Internal Mic Port" :
                     (strlen(cur.active_port) > 0 ? cur.active_port : "Analog PipeWire"));
        } else {
            snprintf(decorated, sizeof(decorated), "%.112s [PipeWire]", cur.name);
        }
        snprintf(cur.name, sizeof(cur.name), "%s", decorated);
    }
    endpoints[(*count)++] = cur;
}

static int parse_pactl_devices(bool is_input, AudioEndpointInfo *endpoints, int start_idx, int max_count) {
    FILE *fp = popen(is_input ? "pactl list sources 2>/dev/null" : "pactl list sinks 2>/dev/null", "r");
    if (!fp) return start_idx;

    int count = start_idx;
    char line[512];
    bool in_block = false;
    bool in_ports = false;
    bool is_monitor = false;
    AudioEndpointInfo cur;
    memset(&cur, 0, sizeof(cur));

    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "Source #", 8) == 0 || strncmp(line, "Sink #", 6) == 0) {
            if (in_block) commit_pactl_endpoint(endpoints, &count, max_count, &cur, is_input, is_monitor);
            memset(&cur, 0, sizeof(cur));
            in_block = true;
            in_ports = false;
            is_monitor = false;
            continue;
        }
        if (!in_block) continue;

        char *p = line;
        while (*p == '\t' || *p == ' ') p++;

        if (strncmp(p, "Ports:", 6) == 0) {
            in_ports = true;
            continue;
        }
        if (strncmp(p, "Active Port:", 12) == 0) {
            in_ports = false;
            const char *v = p + 12;
            while (*v == ' ') v++;
            snprintf(cur.active_port, sizeof(cur.active_port), "%s", v);
            trim_trailing(cur.active_port);
            continue;
        }
        if (in_ports) {
            if (strchr(p, ':') && line[0] == '\t' && line[1] == '\t') {
                char port_id[64] = {0};
                const char *colon = strchr(p, ':');
                size_t plen = (size_t)(colon - p);
                if (plen >= sizeof(port_id)) plen = sizeof(port_id) - 1;
                memcpy(port_id, p, plen);
                port_id[plen] = '\0';
                if (strlen(cur.available_ports) + strlen(port_id) + 3 < sizeof(cur.available_ports)) {
                    if (strlen(cur.available_ports) > 0) strcat(cur.available_ports, ",");
                    strcat(cur.available_ports, port_id);
                }
            } else {
                in_ports = false;
            }
            continue;
        }

        if (strncmp(p, "Name:", 5) == 0) {
            const char *v = p + 5;
            while (*v == ' ') v++;
            snprintf(cur.id, sizeof(cur.id), "%s", v);
            trim_trailing(cur.id);
            if (strstr(cur.id, ".monitor")) is_monitor = true;
        } else if (strncmp(p, "Description:", 12) == 0) {
            const char *v = p + 12;
            while (*v == ' ') v++;
            snprintf(cur.name, sizeof(cur.name), "%s", v);
            trim_trailing(cur.name);
        } else if (strncmp(p, "Sample Specification:", 21) == 0) {
            int ch = 0;
            const char *ch_pos = strstr(p, "ch ");
            if (ch_pos && ch_pos > p) {
                const char *q = ch_pos - 1;
                while (q > p && isdigit((unsigned char)*q)) q--;
                ch = atoi(q + 1);
                if (ch > 0) cur.channels = ch;
            }
        } else if (strncmp(p, "Monitor of Sink:", 16) == 0) {
            const char *v = p + 16;
            while (*v == ' ') v++;
            if (strncmp(v, "n/a", 3) != 0) is_monitor = true;
        }
    }
    if (in_block) commit_pactl_endpoint(endpoints, &count, max_count, &cur, is_input, is_monitor);
    pclose(fp);
    return count;
}

bool audio_resolve_headset_pw_target(char *node_out, size_t node_sz, char *port_out, size_t port_sz) {
    if (node_out && node_sz > 0) node_out[0] = '\0';
    if (port_out && port_sz > 0) port_out[0] = '\0';

    AudioEndpointInfo eps[MAX_ENDPOINTS];
    int n = parse_pactl_devices(true, eps, 0, MAX_ENDPOINTS);
    for (int i = 0; i < n; i++) {
        if (eps[i].is_audio_jack) {
            if (node_out) snprintf(node_out, node_sz, "%s", eps[i].id);
            if (port_out) {
                if (strstr(eps[i].available_ports, "analog-input-headset-mic")) {
                    snprintf(port_out, port_sz, "analog-input-headset-mic");
                } else if (strstr(eps[i].available_ports, "analog-input-mic")) {
                    snprintf(port_out, port_sz, "analog-input-mic");
                } else if (strlen(eps[i].active_port) > 0) {
                    snprintf(port_out, port_sz, "%s", eps[i].active_port);
                } else {
                    snprintf(port_out, port_sz, "analog-input-mic");
                }
            }
            return true;
        }
    }
    return false;
}

bool audio_resolve_analog_pw_sink(char *node_out, size_t node_sz, char *port_out, size_t port_sz, bool hp_plugged) {
    if (node_out && node_sz > 0) node_out[0] = '\0';
    if (port_out && port_sz > 0) port_out[0] = '\0';

    AudioEndpointInfo eps[MAX_ENDPOINTS];
    int n = parse_pactl_devices(false, eps, 0, MAX_ENDPOINTS);
    for (int i = 0; i < n; i++) {
        if (eps[i].is_audio_jack) {
            if (node_out) snprintf(node_out, node_sz, "%s", eps[i].id);
            if (port_out) {
                if (hp_plugged && strstr(eps[i].available_ports, "analog-output-headphones")) {
                    snprintf(port_out, port_sz, "analog-output-headphones");
                } else if (!hp_plugged && strstr(eps[i].available_ports, "analog-output-speaker")) {
                    snprintf(port_out, port_sz, "analog-output-speaker");
                } else if (strstr(eps[i].available_ports, "analog-output-headphones")) {
                    snprintf(port_out, port_sz, "analog-output-headphones");
                } else if (strlen(eps[i].active_port) > 0) {
                    snprintf(port_out, port_sz, "%s", eps[i].active_port);
                }
            }
            return true;
        }
    }
    return false;
}

static int find_pw_node_id_by_name(const char *target_name) {
    if (!target_name || strlen(target_name) == 0) return -1;
    FILE *fp = popen("pw-cli list-objects Node 2>/dev/null", "r");
    if (!fp) return -1;

    char line[512];
    int current_id = -1;
    char cur_name[128] = {0};
    int found_id = -1;

    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, "type PipeWire:Interface:Node")) {
            if (current_id > 0 && strcmp(cur_name, target_name) == 0) {
                found_id = current_id;
                break;
            }
            sscanf(line, " id %d,", &current_id);
            cur_name[0] = '\0';
        } else if (strstr(line, "node.name = \"")) {
            char *q1 = strchr(line, '"');
            char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            if (q1 && q2) {
                size_t len = (size_t)(q2 - (q1 + 1));
                if (len >= sizeof(cur_name)) len = sizeof(cur_name) - 1;
                memcpy(cur_name, q1 + 1, len);
                cur_name[len] = '\0';
            }
        }
    }
    if (found_id < 0 && current_id > 0 && strcmp(cur_name, target_name) == 0) {
        found_id = current_id;
    }
    pclose(fp);
    return found_id;
}

static bool query_default_pw_sink(char *out, size_t sz) {
    if (!out || sz == 0) return false;
    out[0] = '\0';
    FILE *fp = popen("pactl get-default-sink 2>/dev/null", "r");
    if (!fp) return false;
    if (fgets(out, (int)sz, fp)) {
        trim_trailing(out);
    }
    pclose(fp);
    return (strlen(out) > 0 && strcmp(out, "@DEFAULT_SINK@") != 0 && strcmp(out, "auto_null") != 0);
}

bool audio_ensure_pipewire_playback_route(const char *target_sink, PlaybackPortMode port_mode, bool hp_plugged) {
    char pw_sink[128] = {0}, pw_port[64] = {0};
    if (target_sink && strlen(target_sink) > 0 &&
        strcmp(target_sink, "default") != 0 &&
        strncmp(target_sink, "hw:", 3) != 0) {
        snprintf(pw_sink, sizeof(pw_sink), "%s", target_sink);
    } else if (!query_default_pw_sink(pw_sink, sizeof(pw_sink))) {
        if (!audio_resolve_analog_pw_sink(pw_sink, sizeof(pw_sink), pw_port, sizeof(pw_port), hp_plugged)) {
            return false;
        }
    }

    int sink_id = find_pw_node_id_by_name(pw_sink);
    bool is_analog_pci = (strstr(pw_sink, "alsa_output.pci") != NULL);
    bool want_hp = hp_plugged;
    if (port_mode == PLAYBACK_PORT_HEADPHONES) want_hp = true;
    else if (port_mode == PLAYBACK_PORT_SPEAKERS) want_hp = false;

    char cmd[512];
    if (is_analog_pci) {
        const char *desired_port = want_hp ? "analog-output-headphones" : "analog-output-speaker";
        snprintf(cmd, sizeof(cmd),
                 "pactl set-sink-port %s %s >/dev/null 2>&1; "
                 "pactl set-sink-mute %s 0 >/dev/null 2>&1",
                 pw_sink, desired_port, pw_sink);
    } else {
        snprintf(cmd, sizeof(cmd), "pactl set-sink-mute %s 0 >/dev/null 2>&1", pw_sink);
    }
    int rc = system(cmd);
    (void)rc;

    // Raise PipeWire sink volume only if muted or very quiet (< 60%)
    snprintf(cmd, sizeof(cmd), "wpctl get-volume %d 2>/dev/null", sink_id > 0 ? sink_id : 0);
    FILE *vfp = (sink_id > 0) ? popen(cmd, "r") : popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", "r");
    if (vfp) {
        char vline[128] = {0};
        if (fgets(vline, sizeof(vline), vfp)) {
            float cur_vol = 0.0f;
            if (sscanf(vline, "Volume: %f", &cur_vol) == 1 && (cur_vol < 0.60f || strstr(vline, "MUTED"))) {
                if (sink_id > 0) {
                    snprintf(cmd, sizeof(cmd), "wpctl set-mute %d 0 >/dev/null 2>&1; wpctl set-volume %d 0.80 >/dev/null 2>&1",
                             sink_id, sink_id);
                } else {
                    snprintf(cmd, sizeof(cmd), "pactl set-sink-mute %s 0 >/dev/null 2>&1; pactl set-sink-volume %s 80%% >/dev/null 2>&1",
                             pw_sink, pw_sink);
                }
                rc = system(cmd);
                (void)rc;
            }
        }
        pclose(vfp);
    }

    if (is_analog_pci) {
        int card_idx = find_alc294_card_index();
        if (card_idx >= 0) {
            char card_name[32];
            snprintf(card_name, sizeof(card_name), "hw:%d", card_idx);
            snd_ctl_t *ctl = NULL;
            if (snd_ctl_open(&ctl, card_name, 0) >= 0) {
                if (!want_hp) {
                    const char *am_off[] = {"Disabled", "Off"};
                    alsa_set_enum_matching(ctl, "Auto-Mute Mode", am_off, 2);
                }
                alsa_set_bool_all(ctl, "Master Playback Switch", true);
                alsa_ensure_min_volume(ctl, "Master Playback Volume", 50, 80);
                alsa_ensure_min_volume(ctl, "PCM Playback Volume", 70, 95);
                alsa_set_bool_all(ctl, "Headphone Playback Switch", true);
                alsa_ensure_min_volume(ctl, "Headphone Playback Volume", 50, 80);
                if (!want_hp) {
                    alsa_set_bool_all(ctl, "Speaker Playback Switch", true);
                    alsa_ensure_min_volume(ctl, "Speaker Playback Volume", 50, 80);
                }
                snd_ctl_close(ctl);
            }
        }
    }
    return true;
}

bool audio_ensure_pipewire_analog_playback_route(bool hp_plugged) {
    return audio_ensure_pipewire_playback_route("default", PLAYBACK_PORT_AUTO, hp_plugged);
}

bool audio_apply_capture_gain_step(int card_index, int step, float pw_vol) {
    bool ok = false;
    if (card_index >= 0 && step >= 0) {
        char card_name[32];
        snprintf(card_name, sizeof(card_name), "hw:%d", card_index);
        snd_ctl_t *ctl = NULL;
        if (snd_ctl_open(&ctl, card_name, 0) >= 0) {
            ok = alsa_set_int_both(ctl, "Capture Volume", (long)step, false, NULL, NULL);
            snd_ctl_close(ctl);
        }
    }
    if (pw_vol > 0.01f && pw_vol <= 1.25f) {
        char pw_node[128] = {0};
        if (audio_resolve_headset_pw_target(pw_node, sizeof(pw_node), NULL, 0) && strlen(pw_node) > 0) {
            char cmd[256];
            snprintf(cmd, sizeof(cmd), "wpctl set-volume %s %.3f >/dev/null 2>&1", pw_node, pw_vol);
            int rc = system(cmd);
            (void)rc;
        }
    }
    return ok;
}

void audio_configure_headset_jack_capture(int card_index, const InputCalibrationProfile *cal) {
    /* 1. PipeWire / PulseAudio compatibility route FIRST (preferred over raw HDA verbs) */
    char pw_node[128] = {0};
    char pw_port[64] = {0};
    if (audio_resolve_headset_pw_target(pw_node, sizeof(pw_node), pw_port, sizeof(pw_port))) {
        char cmd[512];
        if (strlen(pw_port) > 0) {
            snprintf(cmd, sizeof(cmd), "pactl set-source-port %s %s >/dev/null 2>&1", pw_node, pw_port);
            int rc = system(cmd);
            (void)rc;
        }
        snprintf(cmd, sizeof(cmd), "pactl set-source-mute %s 0 >/dev/null 2>&1", pw_node);
        int rc = system(cmd);
        (void)rc;
    }

    if (card_index < 0) return;

    /* 2. Standard ALSA mixer controls */
    char card_name[32];
    snprintf(card_name, sizeof(card_name), "hw:%d", card_index);
    snd_ctl_t *ctl = NULL;
    if (snd_ctl_open(&ctl, card_name, 0) >= 0) {
        const char *input_src_cands[] = {"Headset Mic", "Front Mic", "Mic"};
        alsa_set_enum_matching(ctl, "Input Source", input_src_cands, 3);
        alsa_set_enum_matching(ctl, "Capture Source", input_src_cands, 3);

        // Disable hardware mic loopback / direct monitoring inside codec to prevent TRRS feedback
        const char *lb_cands[] = {"Disabled", "Off"};
        alsa_set_enum_matching(ctl, "Loopback Mixing", lb_cands, 2);
        alsa_set_bool_all(ctl, "Mic Playback Switch", false);
        alsa_set_bool_all(ctl, "Headset Mic Playback Switch", false);
        alsa_set_bool_all(ctl, "Internal Mic Playback Switch", false);

        // Ensure analog mic boost stays at 0 dB for buffered guitar signal
        int boost_step = (cal && cal->mic_boost_step >= 0) ? cal->mic_boost_step : 0;
        alsa_set_int_both(ctl, "Mic Boost Volume", boost_step, false, NULL, NULL);
        alsa_set_int_both(ctl, "Headset Mic Boost Volume", boost_step, false, NULL, NULL);
        alsa_set_int_both(ctl, "Internal Mic Boost Volume", 0, false, NULL, NULL);

        // Enable capture & playback switches
        alsa_set_bool_all(ctl, "Capture Switch", true);
        alsa_set_bool_all(ctl, "Headphone Playback Switch", true);
        alsa_set_bool_all(ctl, "Master Playback Switch", true);

        // Only raise headphone output from literal zero so audio output is audible
        alsa_set_int_both(ctl, "Headphone Playback Volume", 64, true, NULL, NULL);

        // Apply capture gain ONLY if calibrated (never impose arbitrary hardcoded step!)
        if (cal && cal->hardware_calibrated && cal->capture_vol_step >= 0) {
            alsa_set_int_both(ctl, "Capture Volume", (long)cal->capture_vol_step, false, NULL, NULL);
        }
        snd_ctl_close(ctl);
    }

    if (cal && cal->hardware_calibrated && cal->pipewire_source_vol > 0.01f && strlen(pw_node) > 0) {
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "wpctl set-volume %s %.3f >/dev/null 2>&1", pw_node, cal->pipewire_source_vol);
        int rc = system(cmd);
        (void)rc;
    } else if (strlen(pw_node) > 0) {
        // Recover from crushed WirePlumber source volumes (< 0.25) so passive pickups aren't starved below the Noise Gate
        char vcmd[256];
        snprintf(vcmd, sizeof(vcmd), "wpctl get-volume %s 2>/dev/null", pw_node);
        FILE *vfp = popen(vcmd, "r");
        if (vfp) {
            char vline[128] = {0};
            if (fgets(vline, sizeof(vline), vfp)) {
                float cur_src_vol = 0.0f;
                if (sscanf(vline, "Volume: %f", &cur_src_vol) == 1 && cur_src_vol < 0.25f) {
                    snprintf(vcmd, sizeof(vcmd), "wpctl set-volume %s 0.50 >/dev/null 2>&1", pw_node);
                    int rc = system(vcmd);
                    (void)rc;
                }
            }
            pclose(vfp);
        }
    }

    /* 3. Verify codec state; apply HDA mux fallback ONLY if standard controls left mux off 0x19 */
    CodecAuditState audit;
    inspect_codec_node_state(card_index, &audit);
    if (!audit.mux22_active_19) {
        try_verified_alc294_mux_fallback(card_index, &audit);
    }
}

void audio_enforce_clean_irig_mixer(int card_index) {
    audio_configure_headset_jack_capture(card_index, NULL);
}

bool audio_poll_jack_state_fast(int card_index, bool *out_hp_plugged, bool *out_mic_plugged, HardwareJackStatus *out_status) {
    if (out_hp_plugged) *out_hp_plugged = false;
    if (out_mic_plugged) *out_mic_plugged = false;
    if (out_status) *out_status = JACK_STATUS_UNKNOWN;

    int c = (card_index >= 0) ? card_index : find_alc294_card_index();
    if (c < 0) {
        if (out_status) *out_status = JACK_STATUS_CORB_WEDGED;
        return false;
    }

    CodecAuditState audit;
    inspect_codec_node_state(c, &audit);
    if (audit.invalid_subtree) {
        if (out_status) *out_status = JACK_STATUS_CORB_WEDGED;
        return false;
    }

    bool hp = false, mic = false, has_mic_ctl = false;
    char card_name[32];
    snprintf(card_name, sizeof(card_name), "hw:%d", c);
    snd_ctl_t *ctl = NULL;
    if (snd_ctl_open(&ctl, card_name, 0) >= 0) {
        snd_ctl_elem_id_t *id;
        snd_ctl_elem_value_t *val;
        snd_ctl_elem_id_alloca(&id);
        snd_ctl_elem_value_alloca(&val);

        snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
        snd_ctl_elem_id_set_name(id, "Headphone Jack");
        snd_ctl_elem_value_set_id(val, id);
        if (snd_ctl_elem_read(ctl, val) >= 0) {
            hp = (snd_ctl_elem_value_get_boolean(val, 0) != 0);
        }

        const char *mic_jack_names[] = {"Mic Jack", "Headset Mic Jack"};
        for (int i = 0; i < 2; i++) {
            snd_ctl_elem_id_clear(id);
            snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
            snd_ctl_elem_id_set_name(id, mic_jack_names[i]);
            snd_ctl_elem_value_set_id(val, id);
            if (snd_ctl_elem_read(ctl, val) >= 0) {
                has_mic_ctl = true;
                mic = (snd_ctl_elem_value_get_boolean(val, 0) != 0);
                break;
            }
        }
        snd_ctl_close(ctl);
    }

    if (out_hp_plugged) *out_hp_plugged = hp;
    if (out_mic_plugged) *out_mic_plugged = mic;
    if (out_status) {
        if (mic || audit.mux22_active_19) *out_status = JACK_STATUS_READY_HEADSET_MIC;
        else if (has_mic_ctl || audit.pin19_vref_capable) *out_status = JACK_STATUS_INTERNAL_MIC_ONLY;
        else *out_status = JACK_STATUS_INTERNAL_MIC_ONLY;
    }
    return true;
}

void audio_inspect_hardware_jack(HardwareAudioDiagnostics *diag) {
    memset(diag, 0, sizeof(HardwareAudioDiagnostics));
    diag->alc_card_index = find_alc294_card_index();
    diag->jack_status = JACK_STATUS_UNKNOWN;
    snprintf(diag->active_input_route, sizeof(diag->active_input_route), "Unknown");
    snprintf(diag->codec_name, sizeof(diag->codec_name), "Not detected");

    if (diag->alc_card_index < 0) {
        diag->jack_status = JACK_STATUS_CORB_WEDGED;
        snprintf(diag->status_message, sizeof(diag->status_message),
                 "Built-in analog HDA codec offline or inaccessible. Check audio kernel module state.");
        return;
    }

    CodecAuditState audit;
    inspect_codec_node_state(diag->alc_card_index, &audit);
    snprintf(diag->codec_name, sizeof(diag->codec_name), "%s", audit.codec_name);

    // Check PipeWire source & active port
    char pw_node[128] = {0}, pw_port[64] = {0};
    if (audio_resolve_headset_pw_target(pw_node, sizeof(pw_node), pw_port, sizeof(pw_port))) {
        snprintf(diag->active_pw_source, sizeof(diag->active_pw_source), "%s", pw_node);
        snprintf(diag->active_pw_port, sizeof(diag->active_pw_port), "%s", pw_port);
        diag->headset_port_available = (strstr(pw_port, "mic") != NULL);
    }

    // Check actual ALSA jack sense & mixer values
    bool has_mic_jack_ctl = false;
    char card_name[32];
    snprintf(card_name, sizeof(card_name), "hw:%d", diag->alc_card_index);
    snd_ctl_t *ctl = NULL;
    if (snd_ctl_open(&ctl, card_name, 0) >= 0) {
        snd_ctl_elem_id_t *id;
        snd_ctl_elem_value_t *val;
        snd_ctl_elem_id_alloca(&id);
        snd_ctl_elem_value_alloca(&val);

        snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
        snd_ctl_elem_id_set_name(id, "Headphone Jack");
        snd_ctl_elem_value_set_id(val, id);
        if (snd_ctl_elem_read(ctl, val) >= 0) {
            diag->headphone_plugged = snd_ctl_elem_value_get_boolean(val, 0);
        }

        const char *mic_jack_names[] = {"Mic Jack", "Headset Mic Jack"};
        for (int i = 0; i < 2; i++) {
            snd_ctl_elem_id_clear(id);
            snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
            snd_ctl_elem_id_set_name(id, mic_jack_names[i]);
            snd_ctl_elem_value_set_id(val, id);
            if (snd_ctl_elem_read(ctl, val) >= 0) {
                has_mic_jack_ctl = true;
                diag->headset_mic_plugged = snd_ctl_elem_value_get_boolean(val, 0);
                break;
            }
        }

        long boost_cur = -1, boost_max = 0;
        if (alsa_set_int_both(ctl, "Mic Boost Volume", 0, true, &boost_cur, &boost_max)) {
            diag->mic_boost_cur = boost_cur;
            diag->mic_boost_locked_zero = (boost_cur == 0);
        }
        long cap_cur = 0, cap_max = 63;
        if (alsa_set_int_both(ctl, "Capture Volume", 0, true, &cap_cur, &cap_max)) {
            diag->capture_vol_cur = cap_cur;
            diag->capture_vol_max = cap_max;
        }
        snd_ctl_close(ctl);
    }

    if (audit.invalid_subtree) {
        diag->jack_status = JACK_STATUS_CORB_WEDGED;
        diag->irig_capture_ready = false;
        snprintf(diag->active_input_route, sizeof(diag->active_input_route), "Codec Wedged (Invalid AFG subtree)");
        snprintf(diag->status_message, sizeof(diag->status_message),
                 "%s HDA codec wedged (Invalid AFG subtree / CORB error). Run tools/fix_irig_route.sh or reboot once.",
                 audit.is_alc294 ? "ALC294" : "Analog");
        return;
    }

    if (diag->headset_mic_plugged || audit.mux22_active_19) {
        diag->jack_status = JACK_STATUS_READY_HEADSET_MIC;
        diag->irig_capture_ready = true;
        snprintf(diag->active_input_route, sizeof(diag->active_input_route),
                 "3.5mm Headset Jack (%s)", strlen(pw_port) > 0 ? pw_port : "Node 0x19");
        snprintf(diag->status_message, sizeof(diag->status_message),
                 "3.5mm Headset Jack PLUGGED & ACTIVE (%s | %s | Capture %ld/%ld)",
                 audit.codec_name, strlen(pw_port) > 0 ? pw_port : "Node 0x19",
                 diag->capture_vol_cur, diag->capture_vol_max);
    } else if (has_mic_jack_ctl || audit.pin19_vref_capable) {
        diag->jack_status = JACK_STATUS_INTERNAL_MIC_ONLY;
        diag->irig_capture_ready = false;
        snprintf(diag->active_input_route, sizeof(diag->active_input_route),
                 "Waiting for 3.5mm Headset Plug (Internal Mic)");
        snprintf(diag->status_message, sizeof(diag->status_message),
                 "3.5mm Jack Idle (%s) — Plug iRig (+ headphones) into 3.5mm combo jack",
                 audit.codec_name);
    } else {
        diag->jack_status = JACK_STATUS_INTERNAL_MIC_ONLY;
        diag->irig_capture_ready = false;
        snprintf(diag->active_input_route, sizeof(diag->active_input_route), "Internal Laptop Mic Only");
        snprintf(diag->status_message, sizeof(diag->status_message),
                 "No 3.5mm headset mic pin exposed by %s firmware", audit.codec_name);
    }
}

bool audio_ensure_pipewire_analog_jack_route(void) {
    char pw_node[128] = {0}, pw_port[64] = {0};
    if (!audio_resolve_headset_pw_target(pw_node, sizeof(pw_node), pw_port, sizeof(pw_port))) {
        return false;
    }

    HardwareAudioDiagnostics diag;
    audio_inspect_hardware_jack(&diag);

    char cmd[512];
    if (diag.headset_mic_plugged || diag.headset_port_available) {
        snprintf(cmd, sizeof(cmd), "pactl set-source-port %s %s >/dev/null 2>&1", pw_node, pw_port);
        int rc = system(cmd);
        (void)rc;
    }
    snprintf(cmd, sizeof(cmd), "pactl set-default-source %s >/dev/null 2>&1; pactl set-source-mute %s 0 >/dev/null 2>&1",
             pw_node, pw_node);
    int rc = system(cmd);
    (void)rc;

    if (diag.alc_card_index >= 0 && diag.jack_status != JACK_STATUS_CORB_WEDGED) {
        audio_configure_headset_jack_capture(diag.alc_card_index, NULL);
    }
    return true;
}

static int enumerate_alsa_pcm_endpoints(AudioEndpointInfo *endpoints, int start_idx, int max_count) {
    int count = start_idx;
    int card = -1;
    while (snd_card_next(&card) >= 0 && card >= 0 && count < max_count) {
        char ctl_name[32];
        snprintf(ctl_name, sizeof(ctl_name), "hw:%d", card);
        snd_ctl_t *ctl = NULL;
        if (snd_ctl_open(&ctl, ctl_name, 0) < 0) continue;

        snd_ctl_card_info_t *cinfo;
        snd_ctl_card_info_alloca(&cinfo);
        const char *card_label = ctl_name;
        if (snd_ctl_card_info(ctl, cinfo) >= 0) {
            card_label = snd_ctl_card_info_get_name(cinfo);
        }

        int dev = -1;
        while (snd_ctl_pcm_next_device(ctl, &dev) >= 0 && dev >= 0 && count < max_count) {
            snd_pcm_info_t *pinfo;
            snd_pcm_info_alloca(&pinfo);
            snd_pcm_info_set_device(pinfo, (unsigned int)dev);
            snd_pcm_info_set_subdevice(pinfo, 0);

            snd_pcm_info_set_stream(pinfo, SND_PCM_STREAM_CAPTURE);
            if (snd_ctl_pcm_info(ctl, pinfo) >= 0 && count < max_count) {
                AudioEndpointInfo *ep = &endpoints[count++];
                memset(ep, 0, sizeof(*ep));
                snprintf(ep->id, sizeof(ep->id), "hw:%d,%d", card, dev);
                const char *pcm_name = snd_pcm_info_get_name(pinfo);
                snprintf(ep->name, sizeof(ep->name), "%s: %s (ALSA Direct hw:%d,%d)",
                         card_label, pcm_name ? pcm_name : "PCM", card, dev);
                ep->channels = 2;
                ep->is_input = true;
                ep->is_pipewire = false;
                ep->is_available = true;
                if (strcasestr(card_label, "USB") || (pcm_name && strcasestr(pcm_name, "USB"))) {
                    ep->kind = CAPTURE_DEV_USB_MIC;
                } else {
                    ep->kind = CAPTURE_DEV_HEADSET_MIC;
                    ep->is_audio_jack = (card == find_alc294_card_index() && dev == 0);
                }
            }

            snd_pcm_info_set_stream(pinfo, SND_PCM_STREAM_PLAYBACK);
            if (snd_ctl_pcm_info(ctl, pinfo) >= 0 && count < max_count) {
                AudioEndpointInfo *ep = &endpoints[count++];
                memset(ep, 0, sizeof(*ep));
                snprintf(ep->id, sizeof(ep->id), "hw:%d,%d", card, dev);
                const char *pcm_name = snd_pcm_info_get_name(pinfo);
                snprintf(ep->name, sizeof(ep->name), "%s: %s (ALSA Direct hw:%d,%d)",
                         card_label, pcm_name ? pcm_name : "PCM", card, dev);
                ep->channels = 2;
                ep->is_input = false;
                ep->is_pipewire = false;
                ep->is_available = true;
                ep->is_audio_jack = (card == find_alc294_card_index() && dev == 0);
            }
        }
        snd_ctl_close(ctl);
    }
    return count;
}

int audio_enumerate_endpoints(AudioEndpointInfo *endpoints, int max_count) {
    int count = 0;

    // Logical dedicated 3.5 mm Headset Jack option ONLY if OS actually exposes the analog jack interface
    char pw_node[128] = {0}, pw_port[64] = {0};
    HardwareAudioDiagnostics diag;
    audio_inspect_hardware_jack(&diag);
    bool os_exposes_jack = audio_resolve_headset_pw_target(pw_node, sizeof(pw_node), pw_port, sizeof(pw_port)) ||
                           (diag.alc_card_index >= 0 && diag.jack_status != JACK_STATUS_CORB_WEDGED);

    if (os_exposes_jack && diag.jack_status != JACK_STATUS_CORB_WEDGED && count < max_count) {
        AudioEndpointInfo *jack = &endpoints[count++];
        memset(jack, 0, sizeof(*jack));
        snprintf(jack->id, sizeof(jack->id), "built_in_headset_jack");
        snprintf(jack->name, sizeof(jack->name),
                 "Input Source: Built-in 3.5 mm Headset Jack (%s)",
                 diag.headset_mic_plugged ? "PLUGGED" : "Ready / Auto-Route");
        snprintf(jack->active_port, sizeof(jack->active_port), "%s",
                 strlen(pw_port) > 0 ? pw_port : "analog-input-mic");
        jack->channels = 2;
        jack->kind = CAPTURE_DEV_HEADSET_MIC;
        jack->is_input = true;
        jack->is_pipewire = true;
        jack->is_audio_jack = true;
        jack->is_available = true;
    }

    if (count < max_count) {
        AudioEndpointInfo *ep = &endpoints[count++];
        memset(ep, 0, sizeof(*ep));
        snprintf(ep->id, sizeof(ep->id), "default");
        snprintf(ep->name, sizeof(ep->name), "System Default Input (PipeWire Auto)");
        ep->channels = 2;
        ep->kind = CAPTURE_DEV_SYSTEM_DEFAULT;
        ep->is_input = true;
        ep->is_pipewire = true;
        ep->is_default = true;
        ep->is_available = true;
    }
    if (count < max_count) {
        AudioEndpointInfo *ep = &endpoints[count++];
        memset(ep, 0, sizeof(*ep));
        snprintf(ep->id, sizeof(ep->id), "default");
        snprintf(ep->name, sizeof(ep->name), "System Default Output (PipeWire Auto)");
        ep->channels = 2;
        ep->is_input = false;
        ep->is_pipewire = true;
        ep->is_default = true;
        ep->is_available = true;
    }

    int before_pw = count;
    count = parse_pactl_devices(true, endpoints, count, max_count);
    count = parse_pactl_devices(false, endpoints, count, max_count);

    // Fallback to pw-cli if pactl returned no PipeWire nodes
    if (count == before_pw) {
        FILE *fp = popen("pw-cli list-objects Node 2>/dev/null", "r");
        if (fp) {
            char line[512];
            int current_id = -1;
            char cur_name[128] = {0}, cur_desc[128] = {0}, cur_class[64] = {0};
            while (fgets(line, sizeof(line), fp)) {
                if (strstr(line, "type PipeWire:Interface:Node")) {
                    if (current_id > 0 && count < max_count && !strstr(cur_name, ".monitor") &&
                        (strcmp(cur_class, "Audio/Source") == 0 || strcmp(cur_class, "Audio/Sink") == 0)) {
                        AudioEndpointInfo *ep = &endpoints[count++];
                        memset(ep, 0, sizeof(*ep));
                        snprintf(ep->id, sizeof(ep->id), "%s", cur_name);
                        snprintf(ep->name, sizeof(ep->name), "%s [PipeWire]", strlen(cur_desc) > 0 ? cur_desc : cur_name);
                        ep->channels = 2;
                        ep->is_input = (strcmp(cur_class, "Audio/Source") == 0);
                        ep->is_pipewire = true;
                        ep->is_available = true;
                        ep->is_audio_jack = (strstr(cur_name, "alsa_input.pci") || strstr(cur_name, "alsa_output.pci"));
                        ep->kind = ep->is_audio_jack ? CAPTURE_DEV_HEADSET_MIC : CAPTURE_DEV_UNKNOWN;
                    }
                    sscanf(line, " id %d,", &current_id);
                    cur_name[0] = cur_desc[0] = cur_class[0] = '\0';
                } else {
                    char *dst = NULL;
                    size_t dsize = 0;
                    if (strstr(line, "node.name = \"")) { dst = cur_name; dsize = sizeof(cur_name); }
                    else if (strstr(line, "node.description = \"")) { dst = cur_desc; dsize = sizeof(cur_desc); }
                    else if (strstr(line, "media.class = \"")) { dst = cur_class; dsize = sizeof(cur_class); }
                    if (dst) {
                        char *q1 = strchr(line, '"');
                        char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
                        if (q1 && q2) {
                            size_t len = (size_t)(q2 - (q1 + 1));
                            if (len >= dsize) len = dsize - 1;
                            memcpy(dst, q1 + 1, len);
                            dst[len] = '\0';
                        }
                    }
                }
            }
            pclose(fp);
        }
    }

    count = enumerate_alsa_pcm_endpoints(endpoints, count, max_count);

    if (count < max_count) {
        AudioEndpointInfo *tf = &endpoints[count++];
        memset(tf, 0, sizeof(*tf));
        snprintf(tf->id, sizeof(tf->id), "test_file");
        snprintf(tf->name, sizeof(tf->name), "Simulated Guitar DI Riff (WAV Reference)");
        tf->channels = 1;
        tf->kind = CAPTURE_DEV_TEST_FILE;
        tf->is_input = true;
        tf->is_pipewire = false;
        tf->is_available = true;
    }

    return count;
}

int audio_buffer_size_for_profile(LatencyProfile profile, int fallback_size) {
    switch (profile) {
        case LATENCY_PROFILE_SAFE:     return 512;
        case LATENCY_PROFILE_BALANCED: return 256;
        case LATENCY_PROFILE_LOW:      return 128;
        case LATENCY_PROFILE_ULTRA:    return 64;
        case LATENCY_PROFILE_CUSTOM:
        default:
            return (fallback_size >= 32 && fallback_size <= 4096) ? fallback_size : 64;
    }
}

bool audio_save_calibration_profile(const char *path, const InputCalibrationProfile *cal, const AudioConfig *cfg) {
    if (!path) return false;
    FILE *f = fopen(path, "w");
    if (!f) return false;

    if (cal) {
        fprintf(f, "hardware_calibrated=%d\n", cal->hardware_calibrated ? 1 : 0);
        fprintf(f, "capture_vol_step=%d\n", cal->capture_vol_step);
        fprintf(f, "mic_boost_step=%d\n", cal->mic_boost_step);
        fprintf(f, "pipewire_source_vol=%.4f\n", cal->pipewire_source_vol);
        fprintf(f, "recommended_in_gain_db=%.2f\n", cal->recommended_in_gain_db);
        fprintf(f, "noise_floor_db=%.2f\n", cal->noise_floor_db);
        fprintf(f, "peak_db=%.2f\n", cal->peak_db);
        fprintf(f, "rms_db=%.2f\n", cal->rms_db);
        fprintf(f, "dc_offset=%.6f\n", cal->dc_offset);
    }
    if (cfg) {
        fprintf(f, "backend_type=%d\n", (int)cfg->backend_type);
        fprintf(f, "latency_profile=%d\n", (int)cfg->latency_profile);
        fprintf(f, "output_port_mode=%d\n", (int)cfg->output_port_mode);
        fprintf(f, "sample_rate=%u\n", cfg->sample_rate);
        fprintf(f, "buffer_size=%d\n", cfg->buffer_size);
        fprintf(f, "auto_detect_jack=%d\n", cfg->auto_detect_jack ? 1 : 0);
        fprintf(f, "input_device=%s\n", cfg->input_device);
        fprintf(f, "output_device=%s\n", cfg->output_device);
    }
    fclose(f);
    return true;
}

bool audio_load_calibration_profile(const char *path, InputCalibrationProfile *cal, AudioConfig *cfg) {
    if (!path) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;

    char line[384];
    while (fgets(line, sizeof(line), f)) {
        trim_trailing(line);
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line;
        const char *v = eq + 1;

        if (cal) {
            if (strcmp(k, "hardware_calibrated") == 0) cal->hardware_calibrated = (atoi(v) != 0);
            else if (strcmp(k, "capture_vol_step") == 0) cal->capture_vol_step = atoi(v);
            else if (strcmp(k, "mic_boost_step") == 0) cal->mic_boost_step = atoi(v);
            else if (strcmp(k, "pipewire_source_vol") == 0) cal->pipewire_source_vol = (float)atof(v);
            else if (strcmp(k, "recommended_in_gain_db") == 0) cal->recommended_in_gain_db = (float)atof(v);
            else if (strcmp(k, "noise_floor_db") == 0) cal->noise_floor_db = (float)atof(v);
            else if (strcmp(k, "peak_db") == 0) cal->peak_db = (float)atof(v);
            else if (strcmp(k, "rms_db") == 0) cal->rms_db = (float)atof(v);
            else if (strcmp(k, "dc_offset") == 0) cal->dc_offset = (float)atof(v);
        }
        if (cfg) {
            if (strcmp(k, "backend_type") == 0) cfg->backend_type = (AudioBackendType)atoi(v);
            else if (strcmp(k, "latency_profile") == 0) cfg->latency_profile = (LatencyProfile)atoi(v);
            else if (strcmp(k, "output_port_mode") == 0) cfg->output_port_mode = (PlaybackPortMode)atoi(v);
            else if (strcmp(k, "sample_rate") == 0) cfg->sample_rate = (uint32_t)atoi(v);
            else if (strcmp(k, "buffer_size") == 0) cfg->buffer_size = atoi(v);
            else if (strcmp(k, "auto_detect_jack") == 0) cfg->auto_detect_jack = (atoi(v) != 0);
            else if (strcmp(k, "input_device") == 0) snprintf(cfg->input_device, sizeof(cfg->input_device), "%s", v);
            else if (strcmp(k, "output_device") == 0) snprintf(cfg->output_device, sizeof(cfg->output_device), "%s", v);
        }
    }
    fclose(f);
    return true;
}

void audio_backend_list_devices(void) {
    AudioEndpointInfo eps[MAX_ENDPOINTS];
    int n = audio_enumerate_endpoints(eps, MAX_ENDPOINTS);
    printf("=== Enumerated Audio Endpoints (%d) ===\n", n);
    for (int i = 0; i < n; i++) {
        printf("  [%s | %dch] %-36s | %s\n",
               eps[i].is_input ? "IN " : "OUT",
               eps[i].channels,
               eps[i].id,
               eps[i].name);
    }
    HardwareAudioDiagnostics diag;
    audio_inspect_hardware_jack(&diag);
    printf("=== 3.5mm Audio Jack Diagnostics ===\n");
    printf("  Codec: %s (Card %d) | Status: %s\n", diag.codec_name, diag.alc_card_index, diag.status_message);
    printf("  Headphone Jack: %s | Headset Mic Jack: %s | Mic Boost: %ld | Capture Vol: %ld/%ld\n",
           diag.headphone_plugged ? "PLUGGED" : "UNPLUGGED",
           diag.headset_mic_plugged ? "PLUGGED" : "UNPLUGGED",
           diag.mic_boost_cur, diag.capture_vol_cur, diag.capture_vol_max);
    printf("====================================\n");
}
