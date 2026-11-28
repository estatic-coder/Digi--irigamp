#!/bin/bash
# hw_validation.sh — Non-destructive validation suite for Direct 3.5 mm iRig integration
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(dirname "$SCRIPT_DIR")"
cd "$ROOT_DIR"

echo "==============================================================="
echo "  Antigravity IK Studio — 3.5 mm Jack & DSP Validation Mode"
echo "==============================================================="

PASS=0
FAIL=0

check_ok() {
    echo "  [PASS] $1"
    PASS=$((PASS + 1))
}
check_fail() {
    echo "  [FAIL] $1"
    FAIL=$((FAIL + 1))
}

# 1. Check HDA power_save & codec status
PS_VAL=$(cat /sys/module/snd_hda_intel/parameters/power_save 2>/dev/null || echo "unknown")
if [ "$PS_VAL" = "0" ]; then
    check_ok "snd_hda_intel power_save=0 (prevents AMD CORB sleep lockup)"
else
    check_fail "snd_hda_intel power_save=$PS_VAL (expected 0 — check /etc/tlp.d/99-no-hda-powersave.conf)"
fi

CARD=""
for c in 0 1 2 3; do
    if [ -f "/proc/asound/card${c}/codec#0" ] && grep -q "ALC294\|0x10ec0294\|Realtek ALC" "/proc/asound/card${c}/codec#0" 2>/dev/null; then
        CARD="$c"
        break
    fi
done

if [ -n "$CARD" ]; then
    CODEC_FILE="/proc/asound/card${CARD}/codec#0"
    if grep -q "Invalid AFG subtree" "$CODEC_FILE" 2>/dev/null; then
        check_fail "Codec on card $CARD reports 'Invalid AFG subtree' — hardware reset/reboot required"
    else
        check_ok "Analog codec on card $CARD online (AFG valid)"
        if grep -A5 "Node 0x22" "$CODEC_FILE" 2>/dev/null | grep -q "0x19\*"; then
            check_ok "ALC294 Node 0x22 mux routed to 0x19 (3.5mm headset jack)"
        else
            check_fail "ALC294 Node 0x22 mux not on 0x19* — plug iRig + headphones or run fix_irig_route.sh"
        fi
    fi
else
    check_fail "Analog HDA codec not found in /proc/asound"
fi

# 2. Check PipeWire / PulseAudio headset source port
if command -v pactl >/dev/null 2>&1; then
    PW_ACTIVE_PORT=$(pactl list sources 2>/dev/null | awk '/Name: alsa_input.pci/,/Active Port:/' | grep "Active Port:" | awk '{print $3}')
    if echo "$PW_ACTIVE_PORT" | grep -q "mic"; then
        check_ok "PipeWire analog source port active: $PW_ACTIVE_PORT"
    else
        check_fail "PipeWire analog source port unexpected: '$PW_ACTIVE_PORT'"
    fi
else
    check_fail "pactl not found"
fi

# 3. Build & run unit DSP validation suite
if [ -x "./tools/test_dsp_suite" ]; then
    if ./tools/test_dsp_suite >/dev/null 2>&1; then
        check_ok "tools/test_dsp_suite passed all DSP, calibration & ringbuffer assertions"
    else
        check_fail "tools/test_dsp_suite failed"
    fi
else
    check_fail "tools/test_dsp_suite binary missing (run make)"
fi

# 4. Run 3s live capture probe via irig_diagnostics if codec online
if [ -n "$CARD" ] && ! grep -q "Invalid AFG subtree" "/proc/asound/card${CARD}/codec#0" 2>/dev/null && [ -x "./tools/irig_diagnostics" ]; then
    echo ""
    echo "Capturing 3s live test sample (strum open string if testing guitar)..."
    ./tools/irig_diagnostics 3 /tmp/hw_validation.wav "hw:${CARD},0" || true
fi

echo ""
echo "Summary: PASS=$PASS | FAIL=$FAIL"
[ "$FAIL" -eq 0 ]
