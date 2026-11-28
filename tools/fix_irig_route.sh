#!/bin/bash
# fix_irig_route.sh — Recover ALC294 if wedged, prevent TLP power_save lockup,
# and force Node 0x22 mux to 3.5mm jack (Node 0x19).
set -e

find_alc294_card() {
    for c in 0 1 2 3; do
        if [ -f "/proc/asound/card${c}/codec#0" ] && grep -q "ALC294\|0x10ec0294" "/proc/asound/card${c}/codec#0" 2>/dev/null; then
            echo "$c"
            return 0
        fi
    done
    return 1
}

CARD=$(find_alc294_card || true)
HW="/dev/snd/hwC${CARD}D0"
if [ -z "$CARD" ] || [ ! -c "$HW" ]; then
    echo "ERROR: ALC294 HDA device not found" >&2
    exit 1
fi

echo "ALC294 HDA device: $HW (card $CARD)"

# 1. Disable runtime HDA power_save & prevent TLP from re-enabling it (which wedges AMD CORB)
if [ -d /etc/tlp.d ] && [ ! -f /etc/tlp.d/99-no-hda-powersave.conf ]; then
    echo "  Installing /etc/tlp.d/99-no-hda-powersave.conf (prevents TLP power_save=1 CORB lockup)..."
    printf "# Prevent AMD HDA CORB lockup on ALC294\nSOUND_POWER_SAVE_ON_AC=0\nSOUND_POWER_SAVE_ON_BAT=0\nSOUND_POWER_SAVE_CONTROLLER=N\n" | sudo tee /etc/tlp.d/99-no-hda-powersave.conf >/dev/null
fi
if [ -w /sys/module/snd_hda_intel/parameters/power_save ] || command -v sudo >/dev/null; then
    echo 0 | sudo tee /sys/module/snd_hda_intel/parameters/power_save >/dev/null 2>&1 || true
    echo N | sudo tee /sys/module/snd_hda_intel/parameters/power_save_controller >/dev/null 2>&1 || true
fi

# 2. Check if codec AFG is currently wedged ("Invalid AFG subtree")
if grep -q "Invalid AFG subtree" "/proc/asound/card${CARD}/codec#0" 2>/dev/null; then
    echo ""
    echo "[!] ALC294 codec is currently WEDGED (Invalid AFG subtree / power_save=1 CORB error)."
    echo "    Attempting live snd_hda_intel driver reload..."

    systemctl --user stop wireplumber pipewire-pulse pipewire 2>/dev/null || true
    sleep 0.5
    sudo modprobe -r snd_hda_intel 2>/dev/null || true
    sleep 0.5
    sudo modprobe snd_hda_intel power_save=0 2>/dev/null || true
    sleep 0.8
    systemctl --user start pipewire pipewire-pulse wireplumber 2>/dev/null || true
    sleep 1.0

    CARD=$(find_alc294_card || true)
    HW="/dev/snd/hwC${CARD}D0"
    if [ -z "$CARD" ] || grep -q "Invalid AFG subtree" "/proc/asound/card${CARD}/codec#0" 2>/dev/null; then
        echo ""
        echo "ERROR: AMD HDA CORB controller is hardware-locked in 'Invalid AFG subtree' until reboot."
        echo "       TLP power_save fix has been installed to /etc/tlp.d/99-no-hda-powersave.conf."
        echo "       Please REBOOT once cleanly, then run: bash tools/fix_irig_route.sh"
        exit 2
    fi
    echo "    Live codec recovery SUCCEEDED!"
fi

PY_CMD='
import fcntl, os, struct, sys
HDA_IOCTL_VERB_WRITE = 0xC0084811
fd = os.open(sys.argv[1], os.O_RDWR)
def send(nid, verb, param):
    word = ((nid & 0xff) << 20) | ((verb & 0xfff) << 8) | (param & 0xffff)
    fcntl.ioctl(fd, HDA_IOCTL_VERB_WRITE, struct.pack("II", word, 0))
send(0x22, 0x701, 0x00)   # Node 0x22 mux -> index 0 (Node 0x19 = 3.5mm jack)
send(0x09, 0x300, 0x701A) # Node 0x09 INPUT amp unmute + gain=26 (0x7000 = in|L|R)
send(0x19, 0x707, 0x24)   # Node 0x19: IN_EN | VREF_80
os.close(fd)
print("HDA verbs applied.")
'

echo "  Sending HDA verbs..."
sudo python3 -c "$PY_CMD" "$HW"

echo "  ALSA mixer: Mic Boost=0, Capture Vol=26, Capture Switch=ON, Headphone/Speaker/Master unmuted..."
amixer -c "$CARD" -q set 'Mic Boost Volume' 0,0 2>/dev/null || true
amixer -c "$CARD" -q set 'Capture Volume' 26,26 2>/dev/null || true
amixer -c "$CARD" -q set 'Capture Switch' on,on 2>/dev/null || true
amixer -c "$CARD" -q set 'Internal Mic Boost Volume' 0,0 2>/dev/null || true
amixer -c "$CARD" -q set 'Master' 85% unmute 2>/dev/null || true
amixer -c "$CARD" -q set 'Headphone' 85% unmute 2>/dev/null || true
amixer -c "$CARD" -q set 'Speaker' 75% unmute 2>/dev/null || true

echo "  PipeWire/WirePlumber: route headset mic & analog headphone output..."
pactl set-source-port alsa_input.pci-0000_6a_00.6.analog-stereo analog-input-mic 2>/dev/null || true
pactl set-default-source alsa_input.pci-0000_6a_00.6.analog-stereo 2>/dev/null || true
pactl set-default-sink alsa_output.pci-0000_6a_00.6.analog-stereo 2>/dev/null || true
pactl set-sink-port alsa_output.pci-0000_6a_00.6.analog-stereo analog-output-speaker 2>/dev/null || true
pactl set-sink-mute alsa_output.pci-0000_6a_00.6.analog-stereo 0 2>/dev/null || true
pactl set-sink-port alsa_output.pci-0000_6a_00.6.analog-stereo analog-output-headphones 2>/dev/null || true
pactl set-sink-mute alsa_output.pci-0000_6a_00.6.analog-stereo 0 2>/dev/null || true
pactl set-sink-volume alsa_output.pci-0000_6a_00.6.analog-stereo 80% 2>/dev/null || true
SINK_ID=$(pw-cli list-objects Node 2>/dev/null | awk '/node.name = "alsa_output.pci-0000_6a_00.6.analog-stereo"/{print last} /id [0-9]+,/{match($0,/id ([0-9]+)/,a); last=a[1]}')
[ -n "$SINK_ID" ] && XDG_RUNTIME_DIR="/run/user/$(id -u)" wpctl set-default "$SINK_ID" 2>/dev/null || true
XDG_RUNTIME_DIR="/run/user/$(id -u)" wpctl set-volume alsa_input.pci-0000_6a_00.6.analog-stereo 0.50 2>/dev/null || true

echo ""
echo "Done. Node 0x22 state:"
grep -A4 "Node 0x22" "/proc/asound/card${CARD}/codec#0" || true
