# VOLTARA Studio

**Shape Your Sound.**

**VOLTARA Studio** (`desktop_amp` & `guitar_amp_cli`) is a low-latency, real-time C99/GTK3/WebKit2GTK electric guitar amplifier, pedalboard, and dual-mic cabinet workstation for Linux. It supports PipeWire native duplex audio (down to 64-frame ultra-low quantum) and ALSA direct `hw:X,Y` I/O, with dedicated support for capturing an **Original Analog iRig** through a laptop's built-in 3.5 mm CTIA combo headset jack (such as Realtek ALC294 systems).

---

## Features

- **7 Virtual Amplifier Models & Swappable Power Tubes**:
  - Clean (*Fender Twin Reverb*), Blues (*Fender Tweed 5F6-A*), Crunch (*Marshall 1959 Plexi*), Classic OD (*Marshall JCM800*), British (*Vox AC30 Top Boost*), High Gain (*Soldano SLO-100*), Modern Metal (*Mesa Dual Rectifier / 5150*), plus 6L6/EL34/EL84/6V6 power-tube selection and interactive 3-band EQ + Presence, Master, and Volume controls.
- **12 Stompbox & 19" Rack Effects (Re-orderable Pre/Post Signal Chain)**:
  - *Default Pre-Amp*: Noise Gate, Compressor, Wah / Auto-Wah, Tube OD, Distortion, Fuzz Face, 5-Band EQ.
  - *Default Post-Amp*: Stereo Chorus, Jet Flanger, 4-Stage Phaser, Analog Delay (with Tap Tempo), Hall Reverb.
- **Dual-Mic Cabinet & Room Studio (FIR Convolution)**:
  - 5 bundled impulse responses (`4x12_vintage30_sm57.wav`, `4x12_greenback_r121.wav`, `2x12_ac30_alnico_blue.wav`, `1x12_deluxe_clean.wav`, `4x12_recto_modern_metal.wav`) plus custom `.WAV` IR import.
  - Dual virtual mics (SM57, R121, U87, MD421) with independent cone axis, distance, blend level, stereo pan, and room ambience width.
- **Analog 3.5 mm Jack / iRig Integration & Conditioning**:
  - Automatic 3.5 mm jack hotplug detection, ALSA codec inspection (`tools/hda_verb_helper` + `tools/fix_irig_route.sh`), `Mic Boost` lock to `0 dB`, 2-stage Input Calibration Wizard, 50/60 Hz hum notch filters, iRig Anti-Feedback Guard, safe Direct Monitor, **Test Input (2s)**, **Test Output** chime, and **Loopback Latency Test**.
  - Selectable analog playback port routing (`Auto (Jack Sense)`, `Headphones (3.5mm iRig Jack)`, or `Laptop Speakers (Unmute)` with ALSA `Auto-Mute Mode` bypass) alongside PipeWire default sink support (Bluetooth/USB/HDMI).
- **Practice & Recording Suite**:
  - **UltraTuner**: Chromatic + multi-tuning string guide (E Standard, Drop D, etc.) + persistent footer mini-tuner.
  - **60s Guitar Practice Looper** with Overdub & Undo.
  - **Backing Track SpeedTrainer**: Load `.WAV` tracks with scrub bar, loop toggle, and speed/volume control.
  - **Metronome & Tempo** (40–240 BPM; 4/4, 3/4, 2/4, 6/8) synced with Tap Tempo.
  - **Studio WAV Recorder**: Record processed rig audio (`/tmp/guitar_amp_recording.wav`) or raw dry guitar DI (`/tmp/guitar_dry_di.wav`) for re-amping.
- **12 Factory Rigs & `.voltara` Preset Format**:
  - Persistent preset slots plus **Export `.voltara`** / **Import `.voltara`** (backward-compatible with `.rig.json` presets).
- **ALSA MIDI Control**:
  - Exposes ALSA sequencer port `MIDI In`: Program Change switches presets (`0–11`), CC `1` / `11` controls Wah position, and CC `64` (`>= 64`) triggers Looper REC/PLAY/OVERDUB.

---

## System Requirements & Dependencies

### Hardware Setup (Original Analog iRig via 3.5 mm Combo Jack)

1. Connect your electric guitar to the iRig `1/4"` input jack.
2. If monitoring through wired headphones or external speakers connected to the iRig, plug them into the iRig's `3.5 mm` output jack **first**, then plug the iRig TRRS (`Tip=L`, `Ring1=R`, `Ring2=GND`, `Sleeve=Mic`) into the laptop's 3.5 mm combo jack.
3. If listening on **laptop built-in speakers** while the iRig is plugged into the 3.5 mm jack, open the **Audio I/O** tab and set the port dropdown to **`Port: Laptop Speakers (Unmute)`**.
4. USB audio interfaces, USB microphones, Bluetooth headphones/speakers, and PipeWire system defaults are also supported via **Audio I/O**.

### Packages

**Arch Linux:**
```bash
sudo pacman -S --needed base-devel pkgconf alsa-lib alsa-utils pipewire pipewire-pulse wireplumber gtk3 webkit2gtk-4.1
```

**Ubuntu / Debian:**
```bash
sudo apt update
sudo apt install -y build-essential pkg-config libasound2-dev alsa-utils libpipewire-0.3-dev pipewire-pulse wireplumber libgtk-3-dev libwebkit2gtk-4.1-dev
```

### Real-Time Audio Permissions (Recommended)

Add your user to the `audio` group and configure real-time limits:

```bash
sudo usermod -aG audio "$USER"
```

Create `/etc/security/limits.d/99-realtime.conf`:

```conf
@audio - rtprio 95
@audio - memlock unlimited
```

Log out and back in (or run `newgrp audio` in your current shell) for group membership to take effect.

---

## Building

Clone or enter the repository directory and build with `PROJECT_DIR_VAL` set to your checkout path (so the desktop binary finds `ui/`, `ir_profiles/`, and `presets/`):

```bash
cd /path/to/guitar_amp_project
make PROJECT_DIR_VAL="$(pwd)"
```

*(If building directly from `/home/zeraphynx/Projects/guitar_amp_project`, plain `make` works as-is. You can also update `PROJECT_DIR_VAL` permanently in [Makefile](file:///home/zeraphynx/Projects/guitar_amp_project/Makefile).)*

Build targets produced by `make`:
- `desktop_amp` — Full **VOLTARA Studio** native desktop application
- `guitar_amp_cli` — Lightweight terminal engine & real-time meter monitor
- `tools/irig_diagnostics` — ALSA capture diagnostics & WAV capture probe
- `tools/test_dsp_suite` — Automated DSP, calibration, and ringbuffer test suite
- `tools/hda_verb_helper` — Minimal HDA verb ioctl helper for ALC294 3.5 mm mux recovery

---

## Optional ALC294 / AMD HDA Combo-Jack Setup (Linux Laptops)

On laptops with Realtek ALC294 + AMD HDA controllers (`snd_hda_intel`), codec power-saving can wedge the HDA CORB (`Invalid AFG subtree`) or leave capture mux `Node 0x22` away from the 3.5 mm headset pin (`Node 0x19`).

1. Enable unprivileged HDA verb fallback for the `audio` group (optional):
   ```bash
   sudo chown root:audio tools/hda_verb_helper
   sudo chmod 2755 tools/hda_verb_helper
   ```
2. Run the recovery & routing script if the 3.5 mm jack is silent or wedged:
   ```bash
   bash tools/fix_irig_route.sh
   ```
   If it installs `/etc/tlp.d/99-no-hda-powersave.conf` and reports an `Invalid AFG subtree` hardware lock, reboot once and re-run `bash tools/fix_irig_route.sh`.
3. Verify codec status and DSP tests:
   ```bash
   bash tools/hw_validation.sh
   ```

---

## Usage

### 1. Desktop Studio (`./desktop_amp`)

```bash
./desktop_amp
```

Optional startup flags:
- `--test-file <path.wav>` — Run using a WAV file instead of live capture (for example `test_recordings/simulated_passive_pickup.wav`)
- `--backend <pipewire|alsa>` — Choose PipeWire duplex (default) or ALSA direct
- `--input <device>` — PipeWire source name, `built_in_headset_jack`, `default`, or ALSA `hw:X,Y`
- `--output <device>` — PipeWire sink name, `default`, or ALSA `hw:X,Y`
- `--buffer <frames>` — Set buffer/quantum frames (`32`, `64`, `128`, `256`, `512`)

### 2. First-Time Guitar Calibration Inside the App

1. Open the **Audio I/O** tab.
2. Confirm **Capture Device** is `built_in_headset_jack` (or your USB audio interface) and **Codec / Status** shows `PLUGGED`.
3. Click **`Test Output`** to verify you hear the stereo test chime through your headphones or speakers.
   - If you hear nothing while the `OUT` meter moves, check **Output Route** in the telemetry strip and select `Port: Headphones (3.5mm iRig Jack)` or `Port: Laptop Speakers (Unmute)`.
4. Click **`Calibrate iRig Input`** and follow the 2-step wizard (2s silent floor + 4s single notes/strumming) to optimize ALSA capture gain and input trim automatically.
5. Click **`Test Input (2s)`** to record 2 seconds of clean guitar DI and play it right back to verify clean tone before adding gain.

### 3. CLI Mode (`./guitar_amp_cli`)

```bash
# List detected PipeWire and ALSA endpoints + 3.5 mm jack state
./guitar_amp_cli --list-devices

# Run live with PipeWire (default 128 frames) or ALSA direct
./guitar_amp_cli
./guitar_amp_cli --backend alsa --input hw:1,0 --output hw:1,0 --buffer 64

# Run simulated DI WAV test
./guitar_amp_cli --test-file test_recordings/simulated_passive_pickup.wav
```

---

## Amplifier Models & Factory Presets

### Amplifier Voicings

| Model | Inspired By | Sonic Character | Default / Matched Cab |
| :--- | :--- | :--- | :--- |
| **Clean** | Fender Twin Reverb | High headroom, sparkling highs, scooped mids | `1x12_deluxe_clean.wav` |
| **Blues** | Fender Tweed 5F6-A | Touch-sensitive warm breakup | `4x12_greenback_r121.wav` |
| **Crunch** | Marshall 1959 Plexi | Classic British rock mid punch | `4x12_greenback_r121.wav` |
| **Classic OD** | Marshall JCM800 | Tight low-end cut, upper-mid roar | `4x12_vintage30_sm57.wav` |
| **British** | Vox AC30 Top Boost | Class-A chime and harmonic bloom | `2x12_ac30_alnico_blue.wav` |
| **High Gain** | Soldano SLO-100 | Cascading lead sustain | `4x12_vintage30_sm57.wav` |
| **Modern Metal** | Mesa Dual Recto / 5150 | Tight low-end, aggressive modern saturation | `4x12_recto_modern_metal.wav` |

### 12 Built-In Rig Presets

1. **Clean Fender Chime**
2. **Texas Blues Breakup**
3. **1959 British Plexi**
4. **JCM800 Roar**
5. **AC30 Chime & Chorus**
6. **Soldano SLO Lead**
7. **Modern Metal 5150**
8. **Ambient Dreamscape**
9. **Jazz Hollowbody Clean**
10. **Funk Auto-Wah Groove**
11. **Stoner Fuzz Wall**
12. **80s Chorus Lead**

---

## Troubleshooting

- **Input meter moves and `OUT` meter moves, but no audio is heard**:
  - Open **Audio I/O** -> click **`Test Output`** and inspect **Output Route**.
  - If using **laptop speakers** with iRig connected, choose **`Port: Laptop Speakers (Unmute)`** so ALSA `Auto-Mute Mode` is disabled.
  - If using **headphones plugged into the iRig**, choose **`Port: Headphones (3.5mm iRig Jack)`**.
  - Check live PipeWire/ALSA state manually:
    ```bash
    pactl get-default-sink && pactl list short sinks && pw-link -l | grep -A3 -E "guitar_out|Playback"
    ```
- **Latency / XRUN cracks at 32f or 64f**:
  - Switch **Latency Profile** in **Audio I/O** from `Ultra-Low (64f)` to `Low Latency (128f)` or `Balanced (256f)` and click **`Apply Audio Settings`**.
- **Hum or high-pitched TRRS feedback squeal**:
  - Enable **`50 Hz Hum Notch`** or **`60 Hz Hum Notch`** in **Audio I/O**, keep **`iRig Anti-Feedback: ON`** in the top banner, and keep **`Direct Monitor`** disabled unless using isolated interfaces.

---

## Project Layout

```text
guitar_amp_project/
├── audio_backend/
│   ├── audio_io.h              # Audio backend interface, jack diagnostics, & config
│   ├── audio_ringbuffer.h      # Lock-free SPSC ringbuffer
│   ├── device_probe.c          # ALSA/PipeWire discovery, mixer/HDA routing, config I/O
│   ├── unified_backend.c       # Native PipeWire duplex & ALSA direct backend
│   └── midi_input.c            # ALSA sequencer MIDI PC/CC controller listener
├── dsp/
│   ├── dsp_types.h             # Core effect, amp, preset, and parameter structs
│   ├── biquad.c / .h           # IIR filter primitives
│   ├── noise_gate.c / .h       # Hysteresis noise gate
│   ├── compressor.c / .h       # VCA RMS/peak compressor
│   ├── tonestack.c / .h        # Passive 3-band EQ + Presence
│   ├── waveshaper.h            # Tube/diode/fuzz saturation curves
│   ├── amp_sim.c / .h          # 7 amplifier models + power-tube sag
│   ├── pedals.c / .h           # 12 stompbox & rack FX algorithms
│   ├── ir_convolver.c / .h     # Dual-mic cab & stereo room FIR convolver
│   ├── tuner.c / .h            # Autocorrelation pitch/cents tuner
│   ├── metronome.c / .h        # Sample-accurate metronome
│   ├── recorder.c / .h         # Lossless WAV recorder
│   ├── looper.c / .h           # 60s practice looper with overdub/undo
│   └── backing_player.c / .h   # Backing track WAV speed/loop player
├── engine/
│   ├── guitar_engine.c / .h    # Real-time DSP chain, calibration, & test tones
│   └── preset_manager.c / .h   # 12 factory rigs & .voltara/.rig.json persistence
├── tools/
│   ├── fix_irig_route.sh       # ALC294 CORB recovery & ALSA/PipeWire mixer setup
│   ├── hda_verb_helper.c       # Unprivileged HDA verb ioctl wrapper (audio group)
│   ├── hw_validation.sh        # Non-destructive codec & DSP test runner
│   ├── irig_diagnostics.c      # CLI ALSA hardware probe & WAV capture check
│   └── test_dsp_suite.c        # Unit & integration DSP verification suite
├── ui/
│   ├── index.html              # VOLTARA Studio layout & inline SVG brand mark
│   ├── css/style.css           # Matte black, graphite & amber-orange theme
│   ├── js/app.js               # Controls, oscilloscope, cab UI, & bridge IPC
│   └── main_desktop.c          # GTK3 + WebKit2GTK host & audio/file dialogs
├── ir_profiles/                # Bundled cabinet impulse response WAVs
├── presets/                    # Saved user presets & hardware config
├── test_recordings/            # Reference DI WAVs for offline testing
├── guitar_amp_cli.c            # Terminal host binary
└── Makefile                    # Unified build configuration
```
# Digi--irigamp
