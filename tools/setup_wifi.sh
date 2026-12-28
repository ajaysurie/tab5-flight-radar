#!/usr/bin/env bash
# Prompt privately for 2.4 GHz Wi-Fi credentials, save to gitignored secrets.yaml,
# compile (fast incremental build), flash the M5Stack Tab5 over USB-C, and show logs.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO_DIR"

ESPHOME_BIN=""
for cand in "$REPO_DIR/../.venv-esphome/bin/esphome" "$REPO_DIR/.venv-esphome/bin/esphome" "$(command -v esphome 2>/dev/null || true)"; do
  if [ -n "$cand" ] && [ -x "$cand" ]; then
    ESPHOME_BIN="$cand"
    break
  fi
done
ESPTOOL_BIN="$(dirname "$ESPHOME_BIN")/esptool"

if [ -z "$ESPHOME_BIN" ]; then
  echo "ERROR: esphome not found." >&2
  exit 1
fi

PORT="$(ls /dev/cu.usb* 2>/dev/null | head -n 1 || true)"
if [ -z "$PORT" ]; then
  echo "ERROR: No Tab5 USB serial device found under /dev/cu.usb*. Plug in via USB-C and re-run." >&2
  exit 1
fi
echo "Found Tab5 on: $PORT"
echo "Note: ESP32-C6 supports 2.4 GHz Wi-Fi only (not 5 GHz-only networks)."
echo

read -r -p "2.4 GHz Wi-Fi SSID: " WIFI_SSID
read -r -s -p "Wi-Fi Password: " WIFI_PASS
echo

if [ -z "$WIFI_SSID" ]; then
  echo "ERROR: SSID cannot be empty." >&2
  exit 1
fi

# Safely YAML-quote credentials using Python
python3 - "$WIFI_SSID" "$WIFI_PASS" <<'PY'
import json, os, sys
ssid, pw = sys.argv[1], sys.argv[2]
with open("secrets.yaml", "w") as f:
    f.write(f"wifi_ssid: {json.dumps(ssid)}\n")
    f.write(f"wifi_password: {json.dumps(pw)}\n")
os.chmod("secrets.yaml", 0o600)
PY

cat > radar-m5-tab5-wifi.yaml <<'YAML'
packages:
  base: !include radar-m5-tab5.yaml

wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password
YAML
chmod 600 radar-m5-tab5-wifi.yaml

# Reuse the already-compiled Tab5 build directory for a fast (~25s) incremental compile
export ESPHOME_BUILD_PATH="build-radar-m5-tab5"
rm -f .esphome/idedata/flight-radar.json

echo
echo "=== Compiling incremental Wi-Fi build ==="
"$ESPHOME_BIN" compile radar-m5-tab5-wifi.yaml

BIN=".esphome/${ESPHOME_BUILD_PATH}/flight-radar/.pioenvs/flight-radar/firmware.factory.bin"
echo
echo "=== Flashing to $PORT ==="
"$ESPTOOL_BIN" --chip esp32p4 --port "$PORT" --baud 460800 write-flash -z --flash-size detect 0x0 "$BIN"

echo
echo "=== Done! Streaming live logs (Ctrl-C to exit) ==="
exec "$ESPHOME_BIN" logs radar-m5-tab5-wifi.yaml --device "$PORT"
