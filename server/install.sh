#!/bin/bash
# esp32-ppp-bridge — Server-side installer
# Run as root on the Ubuntu server connected to the ESP32 via USB.
# Installs pppd config, systemd service, and enables auto-start.

set -euo pipefail

if [ "$EUID" -ne 0 ]; then
    echo "[!] Run as root: sudo $0"
    exit 1
fi

echo "[*] Installing ESP32 PPP Bridge — server side"

CONF_SRC="./pppd-esp32.conf"
CONF_DST="/etc/ppp/peers/esp32"
SERVICE_SRC="./ppp-esp32.service"
SERVICE_DST="/etc/systemd/system/ppp-esp32.service"

if [ ! -f "$CONF_SRC" ]; then
    echo "[!] Missing $CONF_SRC — are you in the server/ directory?"
    exit 1
fi

echo "[1/4] Installing pppd peer config..."
mkdir -p /etc/ppp/peers
cp "$CONF_SRC" "$CONF_DST"
chmod 644 "$CONF_DST"

echo "[2/4] Installing systemd service..."
cp "$SERVICE_SRC" "$SERVICE_DST"
chmod 644 "$SERVICE_DST"
systemctl daemon-reload

echo "[3/4] Enabling auto-start..."
systemctl enable ppp-esp32.service

echo "[4/4] Starting service..."
systemctl start ppp-esp32.service

echo ""
echo "[✓] Installation complete!"
echo "    Check status: systemctl status ppp-esp32.service"
echo "    Monitor logs: journalctl -u ppp-esp32.service -f"
echo ""
echo "    Once the PPP link is up (check with: ip addr show ppp0),"
echo "    connect your laptop to WiFi 'ESP32-Bridge' and SSH:"
echo "      ssh -p 2222 user@192.168.4.1"
