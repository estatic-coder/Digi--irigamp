#!/usr/bin/env bash
set -uo pipefail
exec 2>&1
echo "=== Attempting PCI remove + rescan of 0000:6a:00.6 ==="
modprobe -r snd_hda_intel 2>&1 || true
modprobe -r snd_hda_codec_alc269 snd_hda_codec_realtek_lib snd_hda_codec_nvhdmi snd_hda_codec_hdmi snd_hda_codec_generic snd_hda_intel 2>&1 || true
if [ -e /sys/bus/pci/devices/0000:6a:00.6/remove ]; then
  echo 1 > /sys/bus/pci/devices/0000:6a:00.6/remove
  sleep 1
  echo 1 > /sys/bus/pci/rescan
  sleep 1
fi
modprobe snd_hda_intel 2>&1
sleep 1
cat /proc/asound/cards
cat /proc/asound/card1/codec#0 2>&1 | head -n 40
