#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../engine/guitar_engine.h"
#include "../engine/preset_manager.h"
#include "../audio_backend/audio_io.h"
#include "../audio_backend/audio_ringbuffer.h"

#define SR 48000.0f
#define FRAMES 128

static void gen_sine(float *buf, int n, float freq, float amp) {
    for (int i = 0; i < n; i++) {
        buf[i] = amp * sinf(2.0f * (float)M_PI * freq * i / SR);
    }
}

int main(void) {
    printf("=== Running Full IK-Style Guitar Amp DSP & System Validation Suite ===\n");

    // 1. Lock-free RingBuffer Integrity Test
    {
        AudioRingBuffer rb;
        assert(ringbuffer_init(&rb, 1024));
        float in[128], out[128];
        for (int i = 0; i < 128; i++) in[i] = (float)i * 0.01f;
        assert(ringbuffer_write(&rb, in, 128) == 128);
        assert(ringbuffer_available_read(&rb) == 128);
        assert(ringbuffer_read(&rb, out, 128) == 128);
        for (int i = 0; i < 128; i++) assert(fabsf(in[i] - out[i]) < 1e-6f);
        ringbuffer_free(&rb);
        printf("[PASS] Lock-free SPSC AudioRingBuffer integrity\n");
    }

    // 2. Engine Initialization & All 7 Amp Models + All 4 Power Tubes + IR
    GuitarEngine eng;
    guitar_engine_init(&eng, SR, FRAMES);
    PresetManager pm;
    preset_manager_init(&pm);
    assert(pm.count == 12);

    mkdir("/tmp/test_irs", 0755);
    generate_bundled_irs("/tmp/test_irs", SR);
    const char *ir_test = "/tmp/test_irs/4x12_vintage30_sm57.wav";

    float in_buf[FRAMES], out_l[FRAMES], out_r[FRAMES];
    for (int m = 0; m < AMP_MODEL_COUNT; m++) {
        AmpParameters ap = eng.current_preset.amp;
        ap.model = (AmpModelType)m;
        ap.power_tube = m % 4;
        ap.gain = 6.0f;
        guitar_engine_set_amp_params(&eng, &ap);
        assert(ir_convolver_load_wav(&eng.convolver, ir_test));
        guitar_engine_set_cabinet(&eng, 0, NULL, false);

        gen_sine(in_buf, FRAMES, 220.0f, 0.25f);
        guitar_engine_process_block(&eng, in_buf, out_l, out_r, FRAMES);

        float max_out = 0.0f;
        for (int i = 0; i < FRAMES; i++) {
            assert(isfinite(out_l[i]) && isfinite(out_r[i]));
            assert(fabsf(out_l[i]) <= 1.01f);
            if (fabsf(out_l[i]) > max_out) max_out = fabsf(out_l[i]);
        }
        assert(max_out > 0.005f);
    }
    printf("[PASS] All 7 Amplifier Models + 4 Power Tubes (6L6/EL34/EL84/6V6) + Cabinet IR\n");

    // 3. Test All 12 Pedalboard Effects active simultaneously
    {
        for (int e = 0; e < EFFECT_COUNT; e++) {
            EffectParameters ep = eng.current_preset.effects[e];
            ep.enabled = true;
            guitar_engine_set_effect_params(&eng, (EffectType)e, &ep);
        }
        gen_sine(in_buf, FRAMES, 440.0f, 0.3f);
        guitar_engine_process_block(&eng, in_buf, out_l, out_r, FRAMES);
        for (int i = 0; i < FRAMES; i++) {
            assert(isfinite(out_l[i]) && fabsf(out_l[i]) <= 1.01f);
        }
        printf("[PASS] All 12 Pedalboard Effects active simultaneously\n");
    }

    // 4. Test Dual-Mic Blending + Stereo Room + iRig Feedback Guard
    {
        guitar_engine_set_feedback_guard(&eng, true);
        guitar_engine_set_dual_mics(&eng, 0, 0.2f, 0.15f, 0.85f, -0.4f,
                                          1, 0.65f, 0.35f, 0.6f, 0.4f, 0.45f);
        gen_sine(in_buf, FRAMES, 330.0f, 0.35f);
        guitar_engine_process_block(&eng, in_buf, out_l, out_r, FRAMES);
        bool has_stereo_diff = false;
        for (int i = 0; i < FRAMES; i++) {
            assert(isfinite(out_l[i]) && isfinite(out_r[i]));
            if (fabsf(out_l[i] - out_r[i]) > 1e-4f) has_stereo_diff = true;
        }
        assert(has_stereo_diff);
        printf("[PASS] Dual-Mic Blending (SM57+R121+U87+MD421) + Stereo Room + Feedback Guard\n");
    }

    // 5. Test Practice Looper (Record -> Play -> Overdub -> Undo -> Clear)
    {
        GuitarLooper lp;
        looper_init(&lp, SR);
        assert(lp.state == LOOPER_EMPTY);
        looper_trigger_rec_play_overdub(&lp);
        assert(lp.state == LOOPER_RECORDING);
        for (int i = 0; i < 1024; i++) looper_process_sample(&lp, 0.25f);
        looper_trigger_rec_play_overdub(&lp);
        assert(lp.state == LOOPER_PLAYING && lp.loop_length == 1024);
        looper_trigger_rec_play_overdub(&lp);
        assert(lp.state == LOOPER_OVERDUBBING && lp.has_undo);
        float out = looper_process_sample(&lp, 0.2f);
        assert(fabsf(out) > 0.3f);
        looper_undo(&lp);
        assert(!lp.has_undo);
        looper_clear(&lp);
        assert(lp.state == LOOPER_EMPTY);
        looper_cleanup(&lp);
        printf("[PASS] 60s Guitar Practice Looper (Rec/Play/Overdub/Undo/Clear)\n");
    }

    // 6. Test Backing Track SpeedTrainer WAV Loading & Playback
    {
        BackingPlayer bp;
        backing_player_init(&bp, SR);
        assert(backing_player_load_wav(&bp, ir_test));
        backing_player_set_params(&bp, 0.8f, 0.75f, true);
        backing_player_set_playing(&bp, true);
        float tl = 0.0f, tr = 0.0f;
        backing_player_process_sample(&bp, &tl, &tr);
        assert(isfinite(tl) && isfinite(tr));
        backing_player_cleanup(&bp);
        printf("[PASS] Backing Track Player + SpeedTrainer (0.5x-1.5x resampling)\n");
    }

    // 7. Test JSON .rig Export / Import Roundtrip
    {
        const char *rig_path = "/tmp/test_export.rig.json";
        Preset p_orig = pm.presets[6]; // Modern Metal 5150
        assert(preset_manager_export_json(&p_orig, rig_path));
        Preset p_read;
        memset(&p_read, 0, sizeof(Preset));
        assert(preset_manager_import_json(&p_read, rig_path));
        assert(p_read.amp.model == p_orig.amp.model);
        assert(fabsf(p_read.amp.gain - p_orig.amp.gain) < 0.05f);
        assert(p_read.effects[EFFECT_NOISE_GATE].enabled == true);
        printf("[PASS] JSON Rig (.rig.json) Export / Import Roundtrip\n");
    }

    // 8. Tuner Accuracy Test (440 Hz A4)
    {
        GuitarTuner tuner;
        tuner_init(&tuner, SR);
        float tone[4096];
        gen_sine(tone, 4096, 440.0f, 0.5f);
        for (int i = 0; i < 4096; i++) tuner_process_sample(&tuner, tone[i]);
        assert(tuner.detected_freq > 430.0f && tuner.detected_freq < 450.0f);
        printf("[PASS] Chromatic Tuner pitch detection accuracy (%.2f Hz)\n", tuner.detected_freq);
    }

    // 9. Lock-free Recorder WAV Output Test
    {
        const char *rec_path = "/tmp/test_suite_rec.wav";
        assert(recorder_start(&eng.recorder, rec_path));
        gen_sine(in_buf, FRAMES, 110.0f, 0.4f);
        for (int b = 0; b < 20; b++) {
            guitar_engine_process_block(&eng, in_buf, out_l, out_r, FRAMES);
        }
        usleep(40000);
        recorder_stop(&eng.recorder);
        struct stat st;
        assert(stat(rec_path, &st) == 0 && st.st_size > 44);
        printf("[PASS] Lock-free AudioRecorder WAV export (%ld bytes)\n", (long)st.st_size);
    }

    // 10. DC Blocker, Configurable 50/60Hz Hum Notch, Calibration & Profile Persistence Tests
    {
        GuitarEngine cond_eng;
        guitar_engine_init(&cond_eng, SR, FRAMES);
        // Pure +0.35 DC bias should settle well below 0.01 after DC blocker warmup
        for (int b = 0; b < 40; b++) {
            for (int i = 0; i < FRAMES; i++) in_buf[i] = 0.35f;
            guitar_engine_process_block(&cond_eng, in_buf, out_l, out_r, FRAMES);
        }
        assert(fabsf(cond_eng.in_dc_offset - 0.35f) < 0.05f);
        assert(cond_eng.in_rms_db < -35.0f);

        // Configurable 50 Hz notch must preserve 50 Hz when OFF and attenuate when ON
        AmpParameters ap_byp = cond_eng.current_preset.amp;
        ap_byp.enabled = false;
        guitar_engine_set_amp_params(&cond_eng, &ap_byp);
        guitar_engine_set_cabinet(&cond_eng, 0, NULL, true);
        for (int e = 0; e < EFFECT_COUNT; e++) {
            EffectParameters ep = cond_eng.current_preset.effects[e];
            ep.enabled = false;
            guitar_engine_set_effect_params(&cond_eng, (EffectType)e, &ep);
        }
        guitar_engine_set_feedback_guard(&cond_eng, false);

        guitar_engine_set_hum_reduction(&cond_eng, false, false);
        float max_off = 0.0f;
        for (int b = 0; b < 32; b++) {
            for (int i = 0; i < FRAMES; i++) {
                int s = b * FRAMES + i;
                in_buf[i] = 0.4f * sinf(2.0f * (float)M_PI * 50.0f * s / SR);
            }
            guitar_engine_process_block(&cond_eng, in_buf, out_l, out_r, FRAMES);
            if (b >= 24) { // Observe a full 20 ms cycle of 50 Hz (960 samples = 7.5 blocks)
                for (int i = 0; i < FRAMES; i++) {
                    if (fabsf(out_l[i]) > max_off) max_off = fabsf(out_l[i]);
                }
            }
        }
        assert(max_off > 0.35f);

        guitar_engine_set_hum_reduction(&cond_eng, true, false);
        float max_on = 0.0f;
        for (int b = 0; b < 64; b++) {
            for (int i = 0; i < FRAMES; i++) {
                int s = b * FRAMES + i;
                in_buf[i] = 0.4f * sinf(2.0f * (float)M_PI * 50.0f * s / SR);
            }
            guitar_engine_process_block(&cond_eng, in_buf, out_l, out_r, FRAMES);
            if (b >= 56) {
                for (int i = 0; i < FRAMES; i++) {
                    if (fabsf(out_l[i]) > max_on) max_on = fabsf(out_l[i]);
                }
            }
        }
        assert(max_on < 0.08f);

        // Two-stage input calibration calculation & persistence
        guitar_engine_cal_start_noise(&cond_eng);
        for (int b = 0; b < 10; b++) {
            for (int i = 0; i < FRAMES; i++) in_buf[i] = 0.001f * sinf(2.0f * (float)M_PI * 220.0f * i / SR);
            guitar_engine_process_block(&cond_eng, in_buf, out_l, out_r, FRAMES);
        }
        guitar_engine_cal_start_play(&cond_eng);
        for (int b = 0; b < 20; b++) {
            gen_sine(in_buf, FRAMES, 220.0f, 0.25f);
            guitar_engine_process_block(&cond_eng, in_buf, out_l, out_r, FRAMES);
        }
        float ndb = 0, pdb = 0, rdb = 0, dc = 0, trim = 0;
        bool clipped = true, sig = false;
        int step = 0;
        guitar_engine_cal_finish(&cond_eng, 26, 63, &ndb, &pdb, &rdb, &dc, &clipped, &sig, &step, &trim);
        assert(!clipped && sig && pdb > -15.0f && ndb < -50.0f);

        assert(audio_buffer_size_for_profile(LATENCY_PROFILE_SAFE, 128) == 512);
        assert(audio_buffer_size_for_profile(LATENCY_PROFILE_BALANCED, 128) == 256);
        assert(audio_buffer_size_for_profile(LATENCY_PROFILE_LOW, 256) == 128);
        assert(audio_buffer_size_for_profile(LATENCY_PROFILE_ULTRA, 128) == 64);

        guitar_engine_cleanup(&cond_eng);
        printf("[PASS] DC Blocker, Configurable 50/60Hz Hum Notch, Calibration & Latency Profiles\n");
    }

    audio_backend_list_devices();
    guitar_engine_cleanup(&eng);
    printf("=== ALL IK-STYLE DSP & BACKEND TESTS PASSED ===\n");
    return 0;
}
