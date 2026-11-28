#!/bin/bash
exec 2>&1
echo "=== Testing module reload ==="
modprobe -r snd_hda_codec_realtek snd_hda_codec_generic snd_hda_intel
res=$?
echo "modprobe -r result: $res"
modprobe snd_hda_intel
echo "modprobe result: $?"
cat /sys/module/snd_hda_intel/parameters/patch
grep -A 5 "Node 0x19" /proc/asound/card1/codec#0 | grep "Pin Default"
