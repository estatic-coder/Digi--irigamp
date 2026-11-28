#include "amp_sim.h"
#include "waveshaper.h"
#include <math.h>

void amp_sim_init(AmpSim *amp, float sample_rate) {
    amp->sample_rate = sample_rate;
    amp->sag_env = 0.0f;

    biquad_reset(&amp->pre_lowcut);
    biquad_reset(&amp->pre_bright);
    biquad_reset(&amp->pre_mid_boost);
    biquad_reset(&amp->post_de_harsh);

    tonestack_init(&amp->tonestack, sample_rate);

    AmpParameters p = {
        .model = AMP_MODEL_CLEAN,
        .gain = 5.0f,
        .bass = 5.0f,
        .mid = 5.0f,
        .treble = 5.0f,
        .presence = 5.0f,
        .master = 7.0f,
        .volume = 7.0f,
        .enabled = true
    };
    amp_sim_set_params(amp, &p);
}

void amp_sim_set_params(AmpSim *amp, const AmpParameters *params) {
    amp->params = *params;

    // Update tonestack
    tonestack_set(&amp->tonestack, params->bass, params->mid, params->treble, params->presence);

    // Pre-filter voice per amp model
    switch (params->model) {
        case AMP_MODEL_CLEAN: // Fender Twin style
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 65.0f, amp->sample_rate, 0.707f, 0.0f);
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 3200.0f, amp->sample_rate, 0.707f, 3.0f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 800.0f, amp->sample_rate, 0.8f, -2.0f); // slight mid scoop
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 7500.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        case AMP_MODEL_BLUES: // Fender Tweed 5F6-A
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 80.0f, amp->sample_rate, 0.707f, 0.0f);
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 2800.0f, amp->sample_rate, 0.707f, 1.5f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 600.0f, amp->sample_rate, 1.0f, 3.0f); // warm mid push
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 6800.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        case AMP_MODEL_CRUNCH: // Marshall 1959 Plexi
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 120.0f, amp->sample_rate, 0.707f, 0.0f); // tight low cut
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 2500.0f, amp->sample_rate, 0.707f, 3.5f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 900.0f, amp->sample_rate, 1.2f, 4.0f); // upper mid bite
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 6500.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        case AMP_MODEL_CLASSIC_OD: // Marshall JCM800
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 150.0f, amp->sample_rate, 0.707f, 0.0f);
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 3000.0f, amp->sample_rate, 0.707f, 5.0f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 1200.0f, amp->sample_rate, 1.4f, 5.0f);
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 6200.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        case AMP_MODEL_BRITISH: // Vox AC30 Top Boost
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 95.0f, amp->sample_rate, 0.707f, 0.0f);
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 3500.0f, amp->sample_rate, 0.707f, 4.0f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 1000.0f, amp->sample_rate, 1.1f, 3.0f);
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 7000.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        case AMP_MODEL_HIGH_GAIN: // Soldano SLO-100
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 160.0f, amp->sample_rate, 0.707f, 0.0f);
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 2400.0f, amp->sample_rate, 0.707f, 3.0f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 850.0f, amp->sample_rate, 1.5f, 4.5f);
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 6000.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        case AMP_MODEL_MODERN_METAL: // Mesa Dual Rectifier / 5150
            biquad_configure(&amp->pre_lowcut, BIQUAD_HIGHPASS, 180.0f, amp->sample_rate, 0.707f, 0.0f); // ultra-tight bass cut
            biquad_configure(&amp->pre_bright, BIQUAD_HIGHSHELF, 2600.0f, amp->sample_rate, 0.707f, 4.0f);
            biquad_configure(&amp->pre_mid_boost, BIQUAD_PEAK, 1400.0f, amp->sample_rate, 1.8f, 6.0f); // cutting harmonic mid
            biquad_configure(&amp->post_de_harsh, BIQUAD_LOWPASS, 5800.0f, amp->sample_rate, 0.707f, 0.0f);
            break;

        default:
            break;
    }
}

float amp_sim_process(AmpSim *amp, float in) {
    if (!amp->params.enabled) return in;

    // 1. Input pre-filtering
    float s = in;
    s = biquad_process(&amp->pre_lowcut, s);
    s = biquad_process(&amp->pre_bright, s);
    s = biquad_process(&amp->pre_mid_boost, s);

    // 2. Preamp Tube Saturation Stages
    float gain_factor = amp->params.gain * 0.8f + 0.2f;
    float s_pre = s * gain_factor;

    switch (amp->params.model) {
        case AMP_MODEL_CLEAN:
            s_pre = waveshaper_triode(s_pre, 0.05f, 0.8f);
            break;

        case AMP_MODEL_BLUES:
            s_pre = waveshaper_triode(s_pre, 0.2f, 2.5f);
            break;

        case AMP_MODEL_CRUNCH:
            s_pre = waveshaper_triode(s_pre, 0.25f, 4.5f);
            s_pre = waveshaper_triode(s_pre * 1.2f, 0.15f, 2.0f); // 2nd stage
            break;

        case AMP_MODEL_CLASSIC_OD:
            s_pre = waveshaper_triode(s_pre, 0.3f, 7.0f);
            s_pre = waveshaper_triode(s_pre * 1.4f, 0.2f, 3.5f);
            break;

        case AMP_MODEL_BRITISH:
            s_pre = waveshaper_triode(s_pre, 0.15f, 5.0f);
            s_pre = waveshaper_pentode(s_pre * 1.3f, 1.5f);
            break;

        case AMP_MODEL_HIGH_GAIN:
            s_pre = waveshaper_triode(s_pre, 0.35f, 10.0f);
            s_pre = waveshaper_triode(s_pre * 1.5f, 0.25f, 6.0f);
            s_pre = waveshaper_triode(s_pre * 1.2f, 0.15f, 3.0f); // 3-stage Soldano lead
            break;

        case AMP_MODEL_MODERN_METAL:
            s_pre = waveshaper_triode(s_pre, 0.4f, 15.0f);
            s_pre = waveshaper_triode(s_pre * 1.8f, 0.3f, 8.0f);
            s_pre = waveshaper_distortion(s_pre, 2.0f); // sharp aggressive diode-like edge
            break;

        default:
            break;
    }

    // 3. Passive Tonestack (Bass, Mid, Treble, Presence)
    float s_tone = tonestack_process(&amp->tonestack, s_pre);

    // 4. Power Amp Tube Topology Saturation & Dynamic Sag (6L6 / EL34 / EL84 / 6V6)
    float master_drive = amp->params.master * 0.3f + 0.1f;
    float s_power = s_tone;
    float sag_depth = 0.22f;
    switch (amp->params.power_tube) {
        case 1: // EL34 British Push
            s_power = waveshaper_pentode(s_tone * master_drive * 1.15f, 1.15f);
            sag_depth = 0.25f;
            break;
        case 2: // EL84 Class-A Vox Chime
            s_power = waveshaper_triode(s_tone * master_drive * 1.1f, 0.12f, 1.8f);
            sag_depth = 0.32f;
            break;
        case 3: // 6V6 Tweed Warm Compression
            s_power = waveshaper_pentode(s_tone * master_drive * 1.25f, 0.95f);
            sag_depth = 0.36f;
            break;
        case 0: // 6L6 Clean Tight American
        default:
            s_power = waveshaper_pentode(s_tone * master_drive, 0.9f);
            sag_depth = 0.18f;
            break;
    }

    // Dynamic Sag: high current draw reduces power rail voltage
    float env = fabsf(s_power);
    amp->sag_env = env * 0.005f + amp->sag_env * 0.995f;
    float sag_factor = 1.0f - (amp->sag_env * sag_depth);
    s_power *= sag_factor;

    // 5. Post de-harsh smoothing filter (removes unnatural high fizz)
    float s_out = biquad_process(&amp->post_de_harsh, s_power);

    // Master volume scaling (calibrated for 0 dBFS headroom)
    float vol = (amp->params.volume / 10.0f) * 0.75f;
    return s_out * vol;
}
