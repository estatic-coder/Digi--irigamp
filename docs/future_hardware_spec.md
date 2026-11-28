# Future Expansion Proposal: Custom Open-Hardware USB Guitar Audio Interface

## 1. Executive Summary & Purpose

The initial version of our virtual amplifier system successfully utilizes the user's existing **original analog iRig**. 

However, because the analog iRig uses a 3.5 mm TRRS analog path:
1. It shares ground between the high-level headphone output and the high-impedance guitar input (creating cable crosstalk).
2. It operates from the laptop's $+2.5\text{ V}$ mic bias rail, limiting dynamic analog headroom.
3. It relies on the consumer laptop codec's microphone ADC.

If these analog constraints become a bottleneck during critical studio recording, this document specifies a **custom open-hardware USB Audio Class 2.0 (UAC2) replacement interface**.

> [!IMPORTANT]
> This hardware is **not required** for the current system. It represents an optional future DIY upgrade path engineered specifically for Arch Linux without commercial licensing or proprietary drivers.

---

## 2. Hardware Architecture & Block Diagram

```
+---------------------------------------------------------------------------------------------------+
|                        CUSTOM USB HIGH-Z GUITAR INTERFACE (UAC2)                                  |
|                                                                                                   |
|  [1/4" TS Guitar In]                                                                              |
|       │                                                                                           |
|       ▼                                                                                           |
|  [Discrete JFET Hi-Z Preamp] ──> [Anti-Aliasing Filter] ──> [24-Bit / 96kHz ADC]                  |
|  (Z_in = 1.0 MΩ, 3 nV/√Hz)        (Active 3rd-order Bessel)   (Cirrus CS4272 / PCM5102)          |
|                                                                        │ (I2S Bus)                |
|                                                                        ▼                          |
|  [Stereo Headphone Out] <── [24-Bit DAC & HP Amp] <────── [RP2040 / STM32 Microcontroller]       |
|  (3.5mm TRS, 110 dB SNR)    (Texas Instruments TPA6120A2)  (TinyUSB Audio Class 2.0 Engine)       |
|                                                                        │                          |
|                                                                        ▼ (USB 2.0 High-Speed D+/D-)|
|                                                            [Laptop USB-C / USB-A Port]            |
+---------------------------------------------------------------------------------------------------+
```

---

## 3. Detailed Subsystem Specifications

### 3.1 Discrete High-Impedance (Hi-Z) Preamplifier Stage
- **Input Connector**: 1/4" (6.35 mm) Neutrik Neutrik NMJ6HCD2 heavy-duty switched jack.
- **Input Impedance ($Z_{\text{in}}$)**: Exactly $1.0\text{ M}\Omega \parallel 15\text{ pF}$ (standard high-end tube amp input impedance). Prevents high-frequency damping on passive electromagnetic guitar pickups.
- **Topology**: Discrete N-channel JFET (e.g. **J113** or **2SK209**) in source-follower configuration biased by a high-voltage $+9\text{ V}$ to $+12\text{ V}$ rail (boosted via an onboard charge pump).
- **Equivalent Input Noise (EIN)**: $< -118\text{ dBu}$ ($A$-weighted).
- **Dynamic Headroom**: Supports up to $6.0\text{ V}_{\text{p-p}}$ input swing without clipping (handles hot active pickups like EMG 81/85 with 18V mod).

### 3.2 Audio Codec & ADC/DAC
- **Primary Codec**: **Cirrus Logic CS4272** (or Texas Instruments **PCM4202** ADC + **PCM1795** DAC).
- **Bit Depth**: True 24-bit PCM.
- **Sample Rates**: 48,000 Hz and 96,000 Hz native.
- **Dynamic Range (ADC)**: $114\text{ dB}$ ($A$-weighted).
- **THD+N**: $< -100\text{ dB}$ ($0.001\%$).
- **Clocking**: Ultra-low-jitter dual crystal oscillators ($22.5792\text{ MHz}$ for $44.1\text{ kHz}$ multiples, $24.576\text{ MHz}$ for $48/96\text{ kHz}$ multiples) achieving $< 1\text{ ps}$ phase jitter.

### 3.3 USB Audio Class 2.0 (UAC2) Controller
- **Microcontroller**: Raspberry Pi **RP2040** (Dual ARM Cortex-M0+ @ 133 MHz) or **STM32F401**.
- **Firmware**: Open-source TinyUSB UAC2 asynchronous audio endpoint stack.
- **Driver Model**: 100% USB Audio Class 2.0 compliant. **Zero proprietary drivers needed on Linux.** Plug-and-play with ALSA `snd-usb-audio` and PipeWire.
- **Round-Trip Latency**: Sub-3 ms achievable via ALSA MMAP buffers.

### 3.4 Power Supply & Ground Isolation
- **Power Source**: $+5\text{ V}$ USB Bus Power.
- **Filtering**: Dual-stage common-mode choke filter + ferrite beads on USB $V_{\text{BUS}}$ and Ground lines to block PC high-frequency switching noise.
- **Analog Rails**: Isolated low-noise charge pump followed by Texas Instruments **TPS7A4700** ultra-low-noise ($4.17\ \mu\text{V}_{\text{RMS}}$) Linear Dropout (LDO) regulators.

---

## 4. Bill of Materials (BOM) & Estimated DIY Cost

| Subsystem / Component | Key Part Number | Function | Approx Cost (USD) |
| :--- | :--- | :--- | :---: |
| **MCU & USB Interface** | Raspberry Pi RP2040 | USB Audio Class 2.0 Engine | $1.20 |
| **Audio Codec** | Cirrus Logic CS4272-CZZ | 24-bit 192kHz Stereo Audio Codec | $4.80 |
| **JFET Hi-Z Preamp** | ON Semi J113 / OPA1656 | Discrete 1MΩ Input Buffer | $1.10 |
| **Headphone Amplifier** | TI TPA6120A2 / MAX97220 | High-current 32Ω headphone driver | $1.50 |
| **Clock Oscillators** | Abracon ASFLMB (24.576MHz) | Ultra-low jitter master clock | $1.60 |
| **Power Regulators** | TI TPS7A4700 / LM27762 | Ultra-low noise split LDO rails | $2.40 |
| **Passive Components** | 0.1% Thin film resistors, WIMA caps | Precision signal path | $3.50 |
| **Connectors & Chassis** | Neutrik 1/4" + 3.5mm + Extruded Alum | Robust physical housing | $6.00 |
| **Total Estimated DIY Cost** | — | — | **$\approx \$22.00$** |

---

## 5. Conclusion

Until such future expansion is desired, your current **original analog iRig** with our low-latency C DSP engine provides a completely free, highly responsive, and full-featured digital guitar amplifier rig on Arch Linux.
