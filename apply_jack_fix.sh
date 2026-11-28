#!/usr/bin/env bash
set -uo pipefail

echo "=== Applying ALC294 Headset Jack Retask ==="
HW_NODE="/sys/class/sound/hwC1D0"
PCI_DEV="0000:6a:00.6"

# 1. Force codec power to ON (disable autosuspend during reconfig)
if [ -f "$HW_NODE/power/control" ]; then
  echo on > "$HW_NODE/power/control"
fi

# 2. Write Pin Configurations
echo "0x19 0x03a11020" > "$HW_NODE/user_pin_configs"
echo "0x1a 0x03a19020" >> "$HW_NODE/user_pin_configs"

# 3. Attempt sysfs reconfig
echo "Attempting sysfs reconfig..."
if echo 1 > "$HW_NODE/reconfig" 2>/dev/null; then
  echo "[+] Sysfs reconfig succeeded!"
else
  echo "[!] Sysfs reconfig reported busy. Performing PCI audio bus rebind..."
  if [ -d "/sys/bus/pci/drivers/snd_hda_intel" ]; then
    echo "$PCI_DEV" > /sys/bus/pci/drivers/snd_hda_intel/unbind 2>/dev/null || true
    sleep 1
    echo "$PCI_DEV" > /sys/bus/pci/drivers/snd_hda_intel/bind 2>/dev/null || true
    sleep 1
    echo "[+] PCI audio bus rebound!"
  fi
fi

# 4. Check status
echo "--- ALSA Codec Status for Node 0x19 ---"
grep -A 5 "Node 0x19" /proc/asound/card1/codec#0 | grep "Pin Default" || true
echo "=========================================="
