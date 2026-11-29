#!/bin/bash
# fix_irig_route.sh — Recover ALC294 if wedged, install permanent s2idle/D3cold/TLP
# fixes for AMD HDA CORB lockups, and force Node 0x22 mux to 3.5mm jack (Node 0x19).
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

PCI_DEV=$(basename "$(readlink -f "/sys/class/sound/card${CARD}/device" 2>/dev/null || echo "")")
[ -n "$PCI_DEV" ] || PCI_DEV="0000:6a:00.6"

echo "ALC294 HDA device: $HW (card $CARD, PCI $PCI_DEV)"

# 1. Disable runtime HDA power_save, D3cold, and TLP power_save (which wedge AMD CORB)
if [ -d /etc/tlp.d ] && [ ! -f /etc/tlp.d/99-no-hda-powersave.conf ]; then
    echo "  Installing /etc/tlp.d/99-no-hda-powersave.conf..."
    printf "# Prevent AMD HDA CORB lockup on ALC294\nSOUND_POWER_SAVE_ON_AC=0\nSOUND_POWER_SAVE_ON_BAT=0\nSOUND_POWER_SAVE_CONTROLLER=N\n" | sudo tee /etc/tlp.d/99-no-hda-powersave.conf >/dev/null
fi

if ! grep -q "d3cold_allowed" /etc/udev/rules.d/99-hda-no-runtime-pm.rules 2>/dev/null; then
    echo "  Updating /etc/udev/rules.d/99-hda-no-runtime-pm.rules (disable runtime PM & D3cold)..."
    sudo mkdir -p /etc/udev/rules.d
    cat <<'EOF' | sudo tee /etc/udev/rules.d/99-hda-no-runtime-pm.rules >/dev/null
# Keep AMD/Intel HDA PCI controllers active and out of D3cold so CORB/RIRB never desyncs
ACTION=="add", SUBSYSTEM=="pci", ATTR{class}=="0x040300", ATTR{power/control}="on", ATTR{d3cold_allowed}="0"
EOF
    sudo udevadm control --reload-rules 2>/dev/null || true
fi

if [ -f /etc/modprobe.d/alsa-base.conf ] && grep -qx 'options snd-hda-intel model=headset-mic' /etc/modprobe.d/alsa-base.conf 2>/dev/null; then
    echo "  Fixing /etc/modprobe.d/alsa-base.conf (target card 1 ALC294 instead of card 0 NVidia)..."
    echo 'options snd-hda-intel model=,headset-mic' | sudo tee /etc/modprobe.d/alsa-base.conf >/dev/null
fi

if [ ! -f /etc/systemd/system-sleep/99-alc294-s2idle ]; then
    echo "  Installing /etc/systemd/system-sleep/99-alc294-s2idle (unbind/rebind around s2idle)..."
    sudo mkdir -p /etc/systemd/system-sleep
    cat <<EOF | sudo tee /etc/systemd/system-sleep/99-alc294-s2idle >/dev/null
#!/bin/bash
# Prevent AMD Ryzen HDA CORB reset timeout (CORBRP = 65535 / Invalid AFG subtree) on s2idle resume.
PCI_DEV="$PCI_DEV"
DRV="/sys/bus/pci/drivers/snd_hda_intel"
SYS_DEV="/sys/bus/pci/devices/\$PCI_DEV"

case "\$1" in
    pre)
        if [ -e "\$DRV/\$PCI_DEV" ]; then
            echo "\$PCI_DEV" > "\$DRV/unbind" 2>/dev/null || true
        fi
        ;;
    post)
        echo 0 > /sys/module/snd_hda_intel/parameters/power_save 2>/dev/null || true
        echo N > /sys/module/snd_hda_intel/parameters/power_save_controller 2>/dev/null || true
        for dev in /sys/bus/pci/devices/*; do
            if [ "\$(cat "\$dev/class" 2>/dev/null)" = "0x040300" ]; then
                echo on > "\$dev/power/control" 2>/dev/null || true
                [ -w "\$dev/d3cold_allowed" ] && echo 0 > "\$dev/d3cold_allowed" 2>/dev/null || true
            fi
        done
        sleep 0.5
        if [ -d "\$SYS_DEV" ] && [ ! -e "\$DRV/\$PCI_DEV" ]; then
            echo "\$PCI_DEV" > "\$DRV/bind" 2>/dev/null || true
        fi
        sleep 0.3
        for c in 0 1 2 3; do
            if grep -qE "ALC294|0x10ec0294" "/proc/asound/card\${c}/codec#0" 2>/dev/null && \
               grep -q "Invalid AFG subtree" "/proc/asound/card\${c}/codec#0" 2>/dev/null; then
                echo "\$PCI_DEV" > "\$DRV/unbind" 2>/dev/null || true
                [ -w "\$SYS_DEV/remove" ] && echo 1 > "\$SYS_DEV/remove" 2>/dev/null || true
                sleep 0.5
                echo 1 > /sys/bus/pci/rescan 2>/dev/null || true
                break
            fi
        done
        ;;
esac
EOF
    sudo chmod +x /etc/systemd/system-sleep/99-alc294-s2idle
    sudo rm -f /usr/lib/systemd/system-sleep/99-alc294-keepawake 2>/dev/null || true
fi

if [ -w /sys/module/snd_hda_intel/parameters/power_save ] || command -v sudo >/dev/null; then
    echo 0 | sudo tee /sys/module/snd_hda_intel/parameters/power_save >/dev/null 2>&1 || true
    echo N | sudo tee /sys/module/snd_hda_intel/parameters/power_save_controller >/dev/null 2>&1 || true
    echo on | sudo tee "/sys/bus/pci/devices/${PCI_DEV}/power/control" >/dev/null 2>&1 || true
    echo 0 | sudo tee "/sys/bus/pci/devices/${PCI_DEV}/d3cold_allowed" >/dev/null 2>&1 || true
fi

# 2. Check if codec AFG is currently wedged ("Invalid AFG subtree")
if grep -q "Invalid AFG subtree" "/proc/asound/card${CARD}/codec#0" 2>/dev/null; then
    echo ""
    echo "[!] ALC294 codec is currently WEDGED (Invalid AFG subtree / CORBRP = 65535)."
    echo "    Attempting live PCI unbind/remove/rescan on $PCI_DEV..."

    systemctl --user stop wireplumber pipewire-pulse pipewire 2>/dev/null || true
    sleep 0.3
    echo "$PCI_DEV" | sudo tee /sys/bus/pci/drivers/snd_hda_intel/unbind >/dev/null 2>&1 || true
    sleep 0.3
    if [ -e "/sys/bus/pci/devices/${PCI_DEV}/reset" ]; then
        echo 1 | sudo tee "/sys/bus/pci/devices/${PCI_DEV}/reset" >/dev/null 2>&1 || true
    fi
    echo 1 | sudo tee "/sys/bus/pci/devices/${PCI_DEV}/remove" >/dev/null 2>&1 || true
    sleep 0.8
    echo 1 | sudo tee /sys/bus/pci/rescan >/dev/null 2>&1 || true
    sleep 1.0

    CARD=$(find_alc294_card || true)
    if [ -z "$CARD" ] || grep -q "Invalid AFG subtree" "/proc/asound/card${CARD}/codec#0" 2>/dev/null; then
        echo "    PCI rescan did not clear AFG latch; trying full snd_hda_intel reload..."
        sudo modprobe -r snd_hda_intel 2>/dev/null || true
        sleep 0.5
        sudo modprobe snd_hda_intel power_save=0 power_save_controller=N 2>/dev/null || true
        sleep 0.8
        CARD=$(find_alc294_card || true)
    fi

    systemctl --user start pipewire pipewire-pulse wireplumber 2>/dev/null || true
    sleep 1.0

    HW="/dev/snd/hwC${CARD}D0"
    if [ -z "$CARD" ] || grep -q "Invalid AFG subtree" "/proc/asound/card${CARD}/codec#0" 2>/dev/null; then
        echo ""
        echo "ERROR: AMD HDA CORB controller is hardware-locked in 'Invalid AFG subtree' until reboot."
        echo "       Permanent s2idle, D3cold, udev, and modprobe fixes have been installed."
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
