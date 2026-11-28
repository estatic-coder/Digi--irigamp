#!/usr/bin/env bash
set -uo pipefail

exec 2>&1
echo "=== Updating ALC294 Firmware & Modprobe Config ==="
mkdir -p /lib/firmware
cat << 'EOF' > /lib/firmware/alc294-asus-headset.fw
[codec]
0x10ec0294 0x10431074 0

[pincfg]
0x19 0x03a11020
EOF

cat << 'EOF' > /etc/modprobe.d/alc294-headset.conf
# Enable physical 3.5mm headset jack mic on ASUS ROG Strix (ALC294) and prevent AMD CORB sleep lockup
options snd-hda-intel patch=alc294-asus-headset.fw,alc294-asus-headset.fw power_save=0
EOF

echo "=== Killing any leftover processes holding /dev/snd/* ==="
fuser -k -TERM /dev/snd/* 2>/dev/null || true
sleep 0.5

echo "=== Unbinding and reloading snd_hda_intel ==="
if [ -e /sys/bus/pci/drivers/snd_hda_intel/0000:6a:00.6 ]; then
  echo "0000:6a:00.6" > /sys/bus/pci/drivers/snd_hda_intel/unbind || true
fi
if [ -e /sys/bus/pci/devices/0000:6a:00.6/reset ]; then
  echo 1 > /sys/bus/pci/devices/0000:6a:00.6/reset || true
fi

modprobe -r snd_hda_intel 2>&1 || true
modprobe -r snd_hda_codec_alc269 snd_hda_codec_realtek_lib snd_hda_codec_nvhdmi snd_hda_codec_hdmi snd_hda_codec_generic snd_hda_intel 2>&1 || true
sleep 0.5
modprobe snd_hda_intel 2>&1

echo "=== Patch parameter loaded ==="
cat /sys/module/snd_hda_intel/parameters/patch

echo "=== ALSA Codec Node 0x19 / 0x12 / 0x21 ==="
grep -E "Node 0x07|Node 0x08|Node 0x09|Node 0x12|Node 0x19|Node 0x21|Node 0x22|Node 0x23|Node 0x24" -A 10 /proc/asound/card1/codec#0 | head -n 90 || cat /proc/asound/card1/codec#0 | head -n 30
