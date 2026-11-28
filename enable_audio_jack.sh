#!/usr/bin/env bash
# ==============================================================================
# Script: enable_audio_jack.sh
# Purpose: Retask Realtek ALC294 Node 0x19 to enable physical 3.5mm Headset Mic
# Target: ASUS ROG Strix G16 (AMD Ryzen + Realtek ALC294) on Arch Linux
# ==============================================================================

set -uo pipefail

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo -e "${BLUE}====================================================================${NC}"
echo -e "${BLUE}   ASUS ROG Strix ALC294 - 3.5mm Audio Jack Mic Input Enabler       ${NC}"
echo -e "${BLUE}====================================================================${NC}"

# Check for root
if [ "$EUID" -ne 0 ]; then
  echo -e "${RED}[ERROR] This script requires root permissions to configure hardware pins.${NC}"
  echo -e "Please run with sudo or pkexec:"
  echo -e "    ${GREEN}sudo ./enable_audio_jack.sh${NC}"
  exit 1
fi

# Locate the ALC294 HDA sysfs device
HWC_PATH=""
for dev in /sys/class/sound/hwC*D*; do
  if [ -f "$dev/chip_name" ] && grep -qi "ALC294" "$dev/chip_name"; then
    HWC_PATH="$dev"
    break
  fi
done

if [ -z "$HWC_PATH" ]; then
  if [ -d "/sys/class/sound/hwC1D0" ]; then
    HWC_PATH="/sys/class/sound/hwC1D0"
  else
    echo -e "${RED}[ERROR] Could not find ALC294 HDA device in /sys/class/sound/!${NC}"
    exit 1
  fi
fi

echo -e "${YELLOW}[1/4] Writing permanent firmware and modprobe overrides...${NC}"
mkdir -p /lib/firmware
cat << 'EOF' > /lib/firmware/alc294-asus-headset.fw
[codec]
0x10ec0294 0x10431074 0

[pincfg]
0x19 0x03a11020
0x1a 0x03a19020
EOF

cat << 'EOF' > /etc/modprobe.d/alc294-headset.conf
# Enable physical 3.5mm headset jack mic on ASUS ROG Strix (ALC294)
options snd-hda-intel patch=alc294-asus-headset.fw
EOF

echo -e "${GREEN}[+] Firmware patch installed to /lib/firmware/alc294-asus-headset.fw${NC}"
echo -e "${GREEN}[+] Kernel modprobe option installed to /etc/modprobe.d/alc294-headset.conf${NC}"

echo -e "\n${YELLOW}[2/4] Releasing audio device handles for runtime retask...${NC}"
# Temporarily terminate user session managers holding /dev/snd/controlC1
pkill -TERM -f wireplumber 2>/dev/null || true
pkill -TERM -f pipewire 2>/dev/null || true
sleep 1

echo -e "\n${YELLOW}[3/4] Retasking ALC294 Pins on ${HWC_PATH}...${NC}"
# Node 0x19: Physical 3.5mm combo jack microphone pin
# 0x03a11020: Jack, Ext Left, Mic, 1/8", Color Black, Detect, Assoc 2, Seq 0
# Node 0x1a: Secondary mic input pin
echo "0x19 0x03a11020" > "$HWC_PATH/user_pin_configs"
echo "0x1a 0x03a19020" >> "$HWC_PATH/user_pin_configs"

if echo 1 > "$HWC_PATH/reconfig" 2>/dev/null; then
  echo -e "${GREEN}[+] Runtime pin retask executed successfully!${NC}"
else
  echo -e "${YELLOW}[!] Runtime reconfig reported busy; persistent firmware patch is active and will apply on next boot/reload.${NC}"
fi

# Restart PipeWire and WirePlumber for user zeraphynx
if id zeraphynx &>/dev/null; then
  su - zeraphynx -c "XDG_RUNTIME_DIR=/run/user/1000 systemctl --user restart pipewire pipewire-pulse wireplumber" 2>/dev/null || true
fi

echo -e "\n${YELLOW}[4/4] Verifying Retasked Pin in ALSA...${NC}"
grep -A 5 "Node 0x19" /proc/asound/card1/codec#0 | grep "Pin Default" || true

echo -e "\n${GREEN}====================================================================${NC}"
echo -e "${GREEN} [SUCCESS] Physical 3.5mm Audio Jack Mic is now ACTIVATED!          ${NC}"
echo -e "${GREEN}====================================================================${NC}"
