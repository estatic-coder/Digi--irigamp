#include "preset_manager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void init_default_preset_pedals(Preset *p) {
    for (int i = 0; i < EFFECT_COUNT; i++) {
        p->effect_order[i] = i;
        p->effects[i].enabled = false;
    }
    p->amp_chain_pos = 7;

    // Dual-Mic defaults (SM57 + R121 ribbon blend)
    p->mic_type = 0;
    p->mic_off_axis = 0.25f;
    p->mic_distance = 0.20f;
    p->mic1_level = 0.85f;
    p->mic1_pan = -0.15f;
    p->mic2_type = 1;
    p->mic2_off_axis = 0.55f;
    p->mic2_distance = 0.35f;
    p->mic2_level = 0.45f;
    p->mic2_pan = 0.20f;
    p->room_mix = 0.18f;
    p->feedback_guard = true;

    p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = false, .param = {-68.0f, 1.0f, 20.0f, 60.0f}};
    p->effects[EFFECT_COMPRESSOR] = (EffectParameters){.enabled = false, .param = {-20.0f, 3.0f, 10.0f, 100.0f, 2.0f}};
    p->effects[EFFECT_WAH]        = (EffectParameters){.enabled = false, .param = {4.0f, 5.0f, 5.0f}};
    p->effects[EFFECT_OVERDRIVE]  = (EffectParameters){.enabled = false, .param = {3.5f, 5.5f, 5.0f}};
    p->effects[EFFECT_DISTORTION] = (EffectParameters){.enabled = false, .param = {5.0f, 5.0f, 5.0f}};
    p->effects[EFFECT_FUZZ]       = (EffectParameters){.enabled = false, .param = {6.0f, 5.0f, 5.0f}};
    p->effects[EFFECT_EQUALIZER]  = (EffectParameters){.enabled = false, .param = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f}};
    p->effects[EFFECT_CHORUS]     = (EffectParameters){.enabled = false, .param = {1.5f, 5.0f, 4.5f}};
    p->effects[EFFECT_FLANGER]    = (EffectParameters){.enabled = false, .param = {1.0f, 5.0f, 4.0f, 4.5f}};
    p->effects[EFFECT_PHASER]     = (EffectParameters){.enabled = false, .param = {1.2f, 6.0f, 4.0f, 4.5f}};
    p->effects[EFFECT_DELAY]      = (EffectParameters){.enabled = false, .param = {340.0f, 4.0f, 5.0f, 3.5f}};
    p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = false, .param = {4.5f, 3.0f, 5.0f, 2.5f}};
}

static void setup_factory_presets(PresetManager *pm) {
    pm->count = 0;

    // 1. Clean Fender Chime
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Clean Fender Chime");
        p->cabinet_ir_index = 3;
        p->amp = (AmpParameters){.model = AMP_MODEL_CLEAN, .power_tube = 0, .gain = 4.2f, .bass = 5.0f, .mid = 5.0f, .treble = 6.0f, .presence = 5.5f, .master = 7.0f, .volume = 7.2f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-68.0f, 1.0f, 20.0f, 60.0f}};
        p->effects[EFFECT_COMPRESSOR] = (EffectParameters){.enabled = true, .param = {-24.0f, 2.5f, 15.0f, 120.0f, 4.0f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {4.0f, 2.5f, 5.0f, 2.2f}};
    }

    // 2. Texas Blues Breakup
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Texas Blues Breakup");
        p->cabinet_ir_index = 1;
        p->amp = (AmpParameters){.model = AMP_MODEL_BLUES, .power_tube = 3, .gain = 6.2f, .bass = 6.2f, .mid = 6.8f, .treble = 6.0f, .presence = 5.5f, .master = 7.0f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-64.0f, 1.0f, 20.0f, 60.0f}};
        p->effects[EFFECT_OVERDRIVE]  = (EffectParameters){.enabled = true, .param = {3.5f, 6.0f, 5.5f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {4.5f, 4.0f, 4.0f, 2.5f}};
    }

    // 3. 1959 British Plexi
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "1959 British Plexi");
        p->cabinet_ir_index = 1;
        p->amp = (AmpParameters){.model = AMP_MODEL_CRUNCH, .power_tube = 1, .gain = 7.2f, .bass = 5.0f, .mid = 7.5f, .treble = 6.5f, .presence = 7.0f, .master = 8.0f, .volume = 7.0f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-62.0f, 1.0f, 20.0f, 50.0f}};
        p->effects[EFFECT_DELAY]      = (EffectParameters){.enabled = true, .param = {280.0f, 3.5f, 5.0f, 2.5f}};
    }

    // 4. JCM800 Roar
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "JCM800 Roar");
        p->cabinet_ir_index = 0;
        p->amp = (AmpParameters){.model = AMP_MODEL_CLASSIC_OD, .power_tube = 1, .gain = 7.8f, .bass = 5.5f, .mid = 6.5f, .treble = 7.0f, .presence = 6.5f, .master = 6.8f, .volume = 7.0f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-60.0f, 1.0f, 20.0f, 50.0f}};
        p->effects[EFFECT_OVERDRIVE]  = (EffectParameters){.enabled = true, .param = {2.0f, 7.0f, 6.0f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {5.0f, 4.0f, 4.0f, 2.0f}};
    }

    // 5. AC30 Chime & Chorus
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "AC30 Chime & Chorus");
        p->cabinet_ir_index = 2;
        p->amp = (AmpParameters){.model = AMP_MODEL_BRITISH, .power_tube = 2, .gain = 5.2f, .bass = 4.8f, .mid = 6.0f, .treble = 7.2f, .presence = 7.5f, .master = 7.0f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-64.0f, 1.0f, 20.0f, 60.0f}};
        p->effects[EFFECT_CHORUS]     = (EffectParameters){.enabled = true, .param = {1.2f, 5.5f, 4.5f}};
        p->effects[EFFECT_DELAY]      = (EffectParameters){.enabled = true, .param = {380.0f, 4.0f, 6.0f, 3.0f}};
    }

    // 6. Soldano SLO Lead
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Soldano SLO Lead");
        p->cabinet_ir_index = 0;
        p->amp = (AmpParameters){.model = AMP_MODEL_HIGH_GAIN, .power_tube = 0, .gain = 8.4f, .bass = 5.8f, .mid = 6.2f, .treble = 6.5f, .presence = 6.0f, .master = 6.2f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-58.0f, 1.0f, 15.0f, 40.0f}};
        p->effects[EFFECT_DELAY]      = (EffectParameters){.enabled = true, .param = {420.0f, 4.5f, 4.5f, 3.5f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {6.5f, 4.0f, 5.0f, 3.0f}};
    }

    // 7. Modern Metal 5150
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Modern Metal 5150");
        p->cabinet_ir_index = 4;
        p->amp = (AmpParameters){.model = AMP_MODEL_MODERN_METAL, .power_tube = 0, .gain = 8.8f, .bass = 6.8f, .mid = 4.2f, .treble = 7.0f, .presence = 7.2f, .master = 5.8f, .volume = 7.0f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-56.0f, 0.5f, 10.0f, 30.0f}};
        p->effects[EFFECT_EQUALIZER]  = (EffectParameters){.enabled = true, .param = {2.0f, -3.0f, -1.0f, 3.5f, 2.0f}};
    }

    // 8. Ambient Dreamscape
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Ambient Dreamscape");
        p->cabinet_ir_index = 3;
        p->room_mix = 0.45f;
        p->amp = (AmpParameters){.model = AMP_MODEL_CLEAN, .power_tube = 0, .gain = 3.2f, .bass = 5.0f, .mid = 5.0f, .treble = 6.0f, .presence = 6.0f, .master = 7.0f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-52.0f, 1.0f, 20.0f, 60.0f}};
        p->effects[EFFECT_PHASER]     = (EffectParameters){.enabled = true, .param = {0.8f, 6.0f, 4.0f, 4.0f}};
        p->effects[EFFECT_DELAY]      = (EffectParameters){.enabled = true, .param = {500.0f, 6.5f, 4.0f, 5.5f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {9.0f, 2.0f, 7.5f, 6.0f}};
    }

    // 9. Jazz Hollowbody Clean
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Jazz Hollowbody Clean");
        p->cabinet_ir_index = 3;
        p->mic_type = 2; // U87 condenser
        p->mic_off_axis = 0.45f;
        p->amp = (AmpParameters){.model = AMP_MODEL_CLEAN, .power_tube = 0, .gain = 2.2f, .bass = 6.0f, .mid = 6.5f, .treble = 4.2f, .presence = 3.5f, .master = 7.2f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-55.0f, 1.0f, 20.0f, 60.0f}};
        p->effects[EFFECT_COMPRESSOR] = (EffectParameters){.enabled = true, .param = {-18.0f, 3.0f, 12.0f, 120.0f, 2.5f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {3.5f, 5.0f, 4.0f, 2.0f}};
    }

    // 10. Funk Auto-Wah Groove
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Funk Auto-Wah Groove");
        p->cabinet_ir_index = 3;
        p->amp = (AmpParameters){.model = AMP_MODEL_CLEAN, .power_tube = 0, .gain = 3.8f, .bass = 5.4f, .mid = 5.8f, .treble = 6.8f, .presence = 6.5f, .master = 7.0f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-50.0f, 1.0f, 20.0f, 50.0f}};
        p->effects[EFFECT_COMPRESSOR] = (EffectParameters){.enabled = true, .param = {-24.0f, 4.5f, 5.0f, 80.0f, 3.0f}};
        p->effects[EFFECT_WAH]        = (EffectParameters){.enabled = true, .param = {2.0f, 8.5f, 6.5f}};
    }

    // 11. Stoner Fuzz Wall
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "Stoner Fuzz Wall");
        p->cabinet_ir_index = 1;
        p->mic_type = 3; // MD421 punch
        p->amp = (AmpParameters){.model = AMP_MODEL_CRUNCH, .power_tube = 1, .gain = 6.5f, .bass = 7.0f, .mid = 6.0f, .treble = 5.5f, .presence = 5.0f, .master = 7.5f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-46.0f, 1.0f, 20.0f, 50.0f}};
        p->effects[EFFECT_FUZZ]       = (EffectParameters){.enabled = true, .param = {7.5f, 4.5f, 5.5f}};
        p->effects[EFFECT_PHASER]     = (EffectParameters){.enabled = true, .param = {0.6f, 5.5f, 4.5f, 3.5f}};
    }

    // 12. 80s Chorus Stadium Lead
    {
        Preset *p = &pm->presets[pm->count++];
        init_default_preset_pedals(p);
        snprintf(p->name, sizeof(p->name), "80s Chorus Lead");
        p->cabinet_ir_index = 0;
        p->room_mix = 0.35f;
        p->amp = (AmpParameters){.model = AMP_MODEL_CLASSIC_OD, .power_tube = 1, .gain = 8.2f, .bass = 5.5f, .mid = 7.0f, .treble = 7.2f, .presence = 6.8f, .master = 6.8f, .volume = 6.8f, .enabled = true};
        p->effects[EFFECT_NOISE_GATE] = (EffectParameters){.enabled = true, .param = {-46.0f, 1.0f, 15.0f, 45.0f}};
        p->effects[EFFECT_CHORUS]     = (EffectParameters){.enabled = true, .param = {1.8f, 6.0f, 5.0f}};
        p->effects[EFFECT_DELAY]      = (EffectParameters){.enabled = true, .param = {390.0f, 5.0f, 5.0f, 4.0f}};
        p->effects[EFFECT_REVERB]     = (EffectParameters){.enabled = true, .param = {7.5f, 3.0f, 6.0f, 3.5f}};
    }
}

void preset_manager_init(PresetManager *pm) {
    memset(pm, 0, sizeof(PresetManager));
    setup_factory_presets(pm);
    pm->current_index = 0;
}

const Preset *preset_manager_get_current(const PresetManager *pm) {
    if (pm->current_index >= 0 && pm->current_index < pm->count) {
        return &pm->presets[pm->current_index];
    }
    return NULL;
}

bool preset_manager_select(PresetManager *pm, int index) {
    if (index >= 0 && index < pm->count) {
        pm->current_index = index;
        return true;
    }
    return false;
}

void preset_manager_save_current(PresetManager *pm, const Preset *preset) {
    if (pm->current_index >= 0 && pm->current_index < pm->count) {
        pm->presets[pm->current_index] = *preset;
    }
}

bool preset_manager_save_to_file(PresetManager *pm, const char *filepath) {
    FILE *f = fopen(filepath, "wb");
    if (!f) return false;
    fwrite(pm, sizeof(PresetManager), 1, f);
    fclose(f);
    return true;
}

bool preset_manager_load_from_file(PresetManager *pm, const char *filepath) {
    FILE *f = fopen(filepath, "rb");
    if (!f) return false;
    PresetManager tmp;
    size_t n = fread(&tmp, sizeof(PresetManager), 1, f);
    fclose(f);
    if (n == 1 && tmp.count == 12 && tmp.current_index >= 0 && tmp.current_index < tmp.count) {
        *pm = tmp;
        return true;
    }
    return false;
}

bool preset_manager_export_json(const Preset *p, const char *filepath) {
    if (!p || !filepath) return false;
    FILE *f = fopen(filepath, "w");
    if (!f) return false;

    fprintf(f, "{\n  \"name\": \"%s\",\n", p->name);
    fprintf(f, "  \"amp\": {\"model\":%d,\"tube\":%d,\"gain\":%.2f,\"bass\":%.2f,\"mid\":%.2f,\"treble\":%.2f,\"presence\":%.2f,\"master\":%.2f,\"volume\":%.2f},\n",
            p->amp.model, p->amp.power_tube, p->amp.gain, p->amp.bass, p->amp.mid, p->amp.treble, p->amp.presence, p->amp.master, p->amp.volume);
    fprintf(f, "  \"cab\": {\"ir\":%d,\"bypass\":%d,\"m1_t\":%d,\"m1_a\":%.2f,\"m1_d\":%.2f,\"m1_l\":%.2f,\"m1_p\":%.2f,\"m2_t\":%d,\"m2_a\":%.2f,\"m2_d\":%.2f,\"m2_l\":%.2f,\"m2_p\":%.2f,\"room\":%.2f,\"fb_guard\":%d},\n",
            p->cabinet_ir_index, p->cabinet_bypass ? 1 : 0,
            p->mic_type, p->mic_off_axis, p->mic_distance, p->mic1_level, p->mic1_pan,
            p->mic2_type, p->mic2_off_axis, p->mic2_distance, p->mic2_level, p->mic2_pan,
            p->room_mix, p->feedback_guard ? 1 : 0);
    fprintf(f, "  \"effects\": [\n");
    for (int i = 0; i < EFFECT_COUNT; i++) {
        fprintf(f, "    {\"en\":%d,\"p\":[%.2f,%.2f,%.2f,%.2f,%.2f]}%s\n",
                p->effects[i].enabled ? 1 : 0,
                p->effects[i].param[0], p->effects[i].param[1], p->effects[i].param[2],
                p->effects[i].param[3], p->effects[i].param[4],
                (i + 1 < EFFECT_COUNT) ? "," : "");
    }
    fprintf(f, "  ]\n}\n");
    fclose(f);
    return true;
}

bool preset_manager_import_json(Preset *p, const char *filepath) {
    FILE *f = fopen(filepath, "r");
    if (!f) return false;
    char buf[4096];
    size_t len = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[len] = '\0';

    int model=0, tube=0, cab_ir=0, cab_byp=0, m1t=0, m2t=1, fb=1;
    const char *amp_s = strstr(buf, "\"amp\":");
    if (amp_s) {
        sscanf(amp_s, "\"amp\": {\"model\":%d,\"tube\":%d,\"gain\":%f,\"bass\":%f,\"mid\":%f,\"treble\":%f,\"presence\":%f,\"master\":%f,\"volume\":%f}",
               &model, &tube, &p->amp.gain, &p->amp.bass, &p->amp.mid, &p->amp.treble, &p->amp.presence, &p->amp.master, &p->amp.volume);
        p->amp.model = (AmpModelType)model;
        p->amp.power_tube = tube;
    }
    const char *cab_s = strstr(buf, "\"cab\":");
    if (cab_s) {
        sscanf(cab_s, "\"cab\": {\"ir\":%d,\"bypass\":%d,\"m1_t\":%d,\"m1_a\":%f,\"m1_d\":%f,\"m1_l\":%f,\"m1_p\":%f,\"m2_t\":%d,\"m2_a\":%f,\"m2_d\":%f,\"m2_l\":%f,\"m2_p\":%f,\"room\":%f,\"fb_guard\":%d}",
               &cab_ir, &cab_byp, &m1t, &p->mic_off_axis, &p->mic_distance, &p->mic1_level, &p->mic1_pan,
               &m2t, &p->mic2_off_axis, &p->mic2_distance, &p->mic2_level, &p->mic2_pan, &p->room_mix, &fb);
        p->cabinet_ir_index = cab_ir;
        p->cabinet_bypass = (cab_byp != 0);
        p->mic_type = m1t;
        p->mic2_type = m2t;
        p->feedback_guard = (fb != 0);
    }
    const char *fx_s = strstr(buf, "\"effects\":");
    if (fx_s) {
        const char *cur = fx_s;
        for (int i = 0; i < EFFECT_COUNT; i++) {
            cur = strstr(cur, "{\"en\":");
            if (!cur) break;
            int en = 0;
            sscanf(cur, "{\"en\":%d,\"p\":[%f,%f,%f,%f,%f]}",
                   &en, &p->effects[i].param[0], &p->effects[i].param[1],
                   &p->effects[i].param[2], &p->effects[i].param[3], &p->effects[i].param[4]);
            p->effects[i].enabled = (en != 0);
            cur += 6;
        }
    }
    return true;
}
