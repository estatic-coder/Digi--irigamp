#!/bin/bash
exec 2>&1
echo 1 > /sys/class/sound/hwC1D0/reconfig
echo "Reconfig result: $?"
grep -A 5 "Node 0x19" /proc/asound/card1/codec#0 | grep "Pin Default"
