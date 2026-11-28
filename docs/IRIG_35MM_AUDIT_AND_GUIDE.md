# Antigravity IK Studio — Direct 3.5 mm Laptop Audio Input Audit & Guide

## 1. Pre-Modification Audit Findings

Inspection of the original codebase and the live ASUS ROG Strix G16 (Realtek ALC294 on AMD Ryzen SoC) audio stack revealed the following root causes and architectural gaps:

1. **Kernel / Codec Lockup (`Invalid AFG subtree`)**:
   - Even with `options snd-hda-intel power_save=0` in `/etc/modprobe.d/`, TLP's default runtime power policy (`SOUND_POWER_SAVE_ON_AC=1`) re-wrote `1` to `/sys/module/snd_hda_intel/parameters/power_save` after boot, wedging the AMD HDA CORB controller (`Invalid AFG subtree` in `/proc/asound/card1/codec#0`).
   - Current state check: `/sys/module/snd_hda_intel/parameters/power_save` now reads `0`, while `/proc/asound/card1/codec#0` still reports `Invalid AFG subtree` until a clean power-cycle/reboot clears the wedged hardware controller.
2. **Unsafe HDA Verb Bit Layout & Unconditional Verbs**:
   - `audio_hda_route_to_external_jack()` previously sent `0xB009` (Output amp flag, bit 15) instead of an Input amp verb, and sent raw HDA verbs unconditionally on every enforcement pass without verifying codec state or whether standard ALSA/PipeWire controls had already switched the route.
   - `audio_enforce_clean_irig_mixer()` overwrote `Capture Volume` to hardcoded step `26` and WirePlumber volume to `0.35`, fighting user/calibrated gain staging.
3. **Device Detection & Port Visibility**:
   - `audio_enumerate_endpoints()` in [device_probe.c](file:///home/zeraphynx/Projects/guitar_amp_project/audio_backend/device_probe.c) did not populate `active_port`, available ports, channel counts, or device categories (`Internal Mic`, `External Headset Mic`, `USB Mic`, `Bluetooth`), and did not filter out sink `.monitor` loopback sources.
   - `wpctl set-route` failed on modern PipeWire; `pactl set-source-port` is the reliable standard route control.
4. **Latency Reporting & Calibration Gaps**:
   - `audio_backend_get_measured_latency_ms()` returned nominal buffer math (`2 * buffer_size / rate`) rather than actual PipeWire graph timing (`pw_stream_get_time_n()`) or measured loopback round-trip latency.
   - Only single-shot noise gate thresholding existed (`guitar_engine_calibrate_noise_gate()`); there was no DC offset detection, clipping-aware capture gain recommendation, or saved calibration config.
5. **DSP & UI Gaps**:
   - 50 Hz and 60 Hz hum notches in [guitar_engine.c](file:///home/zeraphynx/Projects/guitar_amp_project/engine/guitar_engine.c) were permanently active instead of user-configurable.
   - `#tab-audio` lacked the explicit **Input Source: Built-in 3.5 mm Headset Jack** control, live input RMS/peak/DC/clipping/port readouts, 2-stage calibration wizard, isolated 2s test input button, auto-detect toggle, latency profile selector, and jack hotplug / stream error recovery.

---

## 2. Implemented Changes

### Hardware Detection & Safe Routing ([device_probe.c](file:///home/zeraphynx/Projects/guitar_amp_project/audio_backend/device_probe.c), [audio_io.h](file:///home/zeraphynx/Projects/guitar_amp_project/audio_backend/audio_io.h))
- Queries `pactl list sources` / `pactl list sinks` (plus `pw-cli` fallback) and `snd_card_next()` / `snd_ctl_pcm_next_device()` for full ALSA + PipeWire device, port, channel count, and classification (`CAPTURE_DEV_INTERNAL_MIC`, `CAPTURE_DEV_HEADSET_MIC`, `CAPTURE_DEV_USB_MIC`, `CAPTURE_DEV_BLUETOOTH`).
- Blocks `.monitor` / `Monitor of Sink != n/a` sources from capture selection to prevent output-to-input feedback loops.
- Exposes `"built_in_headset_jack"` (**Input Source: Built-in 3.5 mm Headset Jack**) **only** when the OS actually exposes the analog PCI card / headset mic port.
- `audio_configure_headset_jack_capture()` configures:
  1. PipeWire/PulseAudio port (`pactl set-source-port ... analog-input-mic` / `analog-input-headset-mic`) and unmute.
  2. Standard ALSA controls (`Input Source` / `Capture Source`, `Loopback Mixing = Disabled`, `Mic Playback Switch = Off`, `Mic Boost Volume = 0`, `Capture Switch = On`, `Headphone/Master Playback Switch = On`).
  3. **No arbitrary hardcoded gain writes**: `Capture Volume` is modified only by explicit user/calibration action.
  4. Verified codec mux fallback (`Node 0x22 -> 0x19` and `Node 0x19 -> IN|VREF_80`) runs **only** if AFG is valid, codec is verified ALC294 with Pin `0x19` VREF capability, and standard controls did not already activate `0x19*`, using non-root `/dev/snd/hwCxD0` (`audio` group) or optional setgid helper.
- Added fast sub-millisecond `audio_poll_jack_state_fast()` for UI hotplug detection without spawning subprocesses on the GTK loop.

### Real-Time PipeWire Duplex & Latency ([unified_backend.c](file:///home/zeraphynx/Projects/guitar_amp_project/audio_backend/unified_backend.c))
- Captures native negotiated channels (`param_changed` + `spa_format_audio_raw_parse`), sets `PW_KEY_STREAM_CAPTURE_SINK = "false"`, `PW_KEY_STREAM_DONT_REMIX = "true"`, `PW_KEY_MEDIA_ROLE = "DSP"`, and extracts Channel 0 directly to mono DSP without unnecessary mixing.
- Measures real PipeWire stream timing (`pw_stream_get_time_n()`) + ringbuffer queue depth separately from nominal theoretical buffer latency (`2 * buffer_size / sample_rate`).
- Tracks RT DSP callback average & peak execution time in microseconds.
- Supports **Loopback Latency Measurement** (`audio_measure_loopback_latency_ms`) via atomic RT pulse emission & `CLOCK_MONOTONIC` capture correlation.
- Flags stream errors (`audio_backend_needs_recovery`) for automatic non-blocking stream recovery.

### Signal Conditioning, Calibration & Input Test ([guitar_engine.h](file:///home/zeraphynx/Projects/guitar_amp_project/engine/guitar_engine.h), [guitar_engine.c](file:///home/zeraphynx/Projects/guitar_amp_project/engine/guitar_engine.c))
- Conditioning pipeline: `Raw Capture → 22 Hz DC Blocker → Smoothed Input Gain → Configurable 50/60 Hz Hum Notch → Configurable Feedback Guard → Pre-FX → Amp → Dual-Mic Cab IR → Post-FX → Looper/Backing/Metro/Direct Monitor → Soft Limiter`.
- Two-stage RT-safe calibration (`cal_start_noise` → `cal_start_play` → `cal_finish`) computes noise floor, raw DC bias, playing RMS/peak, clipping events, signal presence, and recommended non-clipping capture step / input trim, persisted in `presets/irig_audio_config.conf`.
- Added isolated 2-second **Test Input** capture & playback buffer (output muted during capture to eliminate acoustic/TRRS feedback) and safe **Direct Monitor** toggle.

### Desktop UI, Hotplug Recovery & Validation ([main_desktop.c](file:///home/zeraphynx/Projects/guitar_amp_project/ui/main_desktop.c), [index.html](file:///home/zeraphynx/Projects/guitar_amp_project/ui/index.html), [app.js](file:///home/zeraphynx/Projects/guitar_amp_project/ui/js/app.js), [hw_validation.sh](file:///home/zeraphynx/Projects/guitar_amp_project/tools/hw_validation.sh))
- Upgraded Audio I/O panel with live status grid, latency profiles (`Safe 512f`, `Balanced 256f`, `Low Latency 128f`), calibration wizard, test input button, loopback latency test, hum notch toggles, direct monitor toggle, and auto-detect hotplug/stream recovery.

---

## 3. Reversible Hardware Procedure (If `Invalid AFG subtree` Persists)

If `/proc/asound/card1/codec#0` still reports `Invalid AFG subtree`, the AMD HDA CORB controller is latched until power cycle/driver reset:

1. **Apply TLP power-save prevention & driver reset**:
   ```bash
   cd /home/zeraphynx/Projects/guitar_amp_project
   bash tools/fix_irig_route.sh
   ```
   If the script reports `hardware-locked in 'Invalid AFG subtree' until reboot`, **reboot once cleanly**.
2. **To reverse** the TLP change at any time:
   ```bash
   sudo rm -f /etc/tlp.d/99-no-hda-powersave.conf
   ```

---

## 4. Build, Verification & Latency Testing Commands

Run in `/home/zeraphynx/Projects/guitar_amp_project`:

```bash
make clean && make
bash tools/hw_validation.sh
./desktop_amp
```

For end-to-end electrical latency measurement (never rely on nominal buffer math alone):
1. Connect a 3.5 mm TRRS-compatible loopback fixture between headphone out and mic in (attenuated line level), or place headphones adjacent to the mic input for acoustic loopback check.
2. Open **Audio I/O → Loopback Test (`⏱️ Loopback Test`)** to measure true hardware ADC→DSP→DAC round-trip latency in milliseconds.
