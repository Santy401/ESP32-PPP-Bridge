#!/bin/bash
# ESP32 PPP Bridge — Firmware build & flash script (LCD display branch)
# Prerequisites: arduino-cli installed, ESP32 core + LCD library:
#   arduino-cli core update-index
#   arduino-cli core install esp32:esp32
#   arduino-cli lib install "LiquidCrystal I2C"

set -euo pipefail

SKETCH="$(dirname "$0")/esp32_ppp_bridge.ino"
BOARD="esp32:esp32:esp32"
OUTDIR="/tmp/esp32-ppp-bridge-build"

echo "[*] Building ESP32 PPP Bridge firmware..."
mkdir -p "$OUTDIR"
arduino-cli compile --fqbn "$BOARD" --output-dir "$OUTDIR" "$SKETCH"

echo ""
echo "[✓] Build complete!"
echo "    Binary: $OUTDIR/esp32_ppp_bridge.ino.merged.bin"
echo ""
echo "    Flash with esptool:"
echo "      esptool.py --chip esp32 --port /dev/ttyUSB0 \\"
echo "        --baud 921600 write_flash 0x0 \\"
echo "        $OUTDIR/esp32_ppp_bridge.ino.merged.bin"
echo ""
echo "    Or run this script with --flash:"
echo "      $0 --flash /dev/ttyUSB0"

if [ "${1:-}" = "--flash" ] && [ -n "${2:-}" ]; then
    PORT="$2"
    echo ""
    echo "[*] Flashing to $PORT..."
    esptool.py --chip esp32 --port "$PORT" --baud 921600 \
        write_flash 0x0 "$OUTDIR/esp32_ppp_bridge.ino.merged.bin"
    echo "[✓] Flash complete!"
fi
