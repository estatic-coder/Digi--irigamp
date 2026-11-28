#!/usr/bin/env bash
# ==============================================================================
# Antigravity Guitar Amplifier: Arch Linux Automated System Setup Script
# ==============================================================================

set -e

echo "=== 1. Checking and Installing System Dependencies ==="
sudo pacman -S --needed base-devel alsa-lib pipewire pipewire-pulse gtk3 webkit2gtk-4.1

echo "=== 2. Configuring Real-Time Audio Permissions ==="
# Add user to audio group if not already present
sudo usermod -aG audio "$USER"

# Configure PAM realtime limits
REALTIME_CONF="/etc/security/limits.d/99-realtime.conf"
if [ ! -f "$REALTIME_CONF" ]; then
    echo "Creating $REALTIME_CONF..."
    sudo bash -c "cat << 'EOF' > $REALTIME_CONF
@audio - rtprio 95
@audio - memlock unlimited
@audio - nice -19
EOF"
    echo "Realtime PAM limits configured successfully."
else
    echo "$REALTIME_CONF already exists."
fi

echo "=== 3. Calibrating ALSA Mixer for Analog iRig ==="
# Lock Mic Boost to 0dB and calibrate Capture Volume on card 1 (Realtek ALC294)
if amixer -c 1 >/dev/null 2>&1; then
    amixer -c 1 sset "Mic Boost" 0% || true
    amixer -c 1 sset "Capture" 65% || true
    echo "ALSA mixer settings calibrated on Card 1."
fi

echo "=== 4. Compiling Guitar Amp Binaries ==="
cd "$(dirname "$0")"
make clean && make

echo "=== 5. Installing Desktop Launcher ==="
mkdir -p "$HOME/.local/share/applications"
cp antigravity-guitar-amp.desktop "$HOME/.local/share/applications/"
update-desktop-database "$HOME/.local/share/applications" || true

echo "=================================================================="
echo " Setup complete! You can now launch 'Antigravity Guitar Amp' from"
echo " your application menu or run ./desktop_amp directly."
echo "=================================================================="
