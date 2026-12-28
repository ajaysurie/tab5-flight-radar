#!/usr/bin/env bash
# Safe per-board ESPHome compile/flash helper.
# Usage:
#   tools/dev_flash.sh radar-m5-tab5.yaml --device /dev/cu.usbmodemXXXX
#   tools/dev_flash.sh radar-m5-tab5.yaml --compile-only
set -euo pipefail

REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO_DIR"

if [ $# -lt 1 ]; then
  echo "Usage: $0 <yaml-file> [--device <serial-port>] [--compile-only] [--logs-only]" >&2
  exit 1
fi

YAML="$1"
shift

DEVICE=""
MODE="run"
while [ $# -gt 0 ]; do
  case "$1" in
    --device)
      DEVICE="${2:?--device requires a port path}"
      shift 2
      ;;
    --compile-only)
      MODE="compile"
      shift
      ;;
    --logs-only)
      MODE="logs"
      shift
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

# Locate esphome binary (prefer workspace .venv-esphome, then PATH)
ESPHOME_BIN=""
for cand in "$REPO_DIR/../.venv-esphome/bin/esphome" "$REPO_DIR/.venv-esphome/bin/esphome" "$(command -v esphome 2>/dev/null || true)"; do
  if [ -n "$cand" ] && [ -x "$cand" ]; then
    ESPHOME_BIN="$cand"
    break
  fi
done
if [ -z "$ESPHOME_BIN" ]; then
  echo "ERROR: esphome not found. Activate your ESPHome 2026.6.x venv first." >&2
  exit 1
fi

SLUG="$(basename "$YAML" .yaml)"
export ESPHOME_BUILD_PATH="build-${SLUG}"

# Clear shared idedata cache to prevent flashing the wrong board's image (see docs/BOARDS.md)
rm -f .esphome/idedata/flight-radar.json

echo "Using: $ESPHOME_BIN ($("$ESPHOME_BIN" version))"
echo "Config: $YAML | Build path: .esphome/${ESPHOME_BUILD_PATH}"

case "$MODE" in
  compile)
    exec "$ESPHOME_BIN" compile "$YAML"
    ;;
  logs)
    if [ -n "$DEVICE" ]; then
      exec "$ESPHOME_BIN" logs "$YAML" --device "$DEVICE"
    else
      exec "$ESPHOME_BIN" logs "$YAML"
    fi
    ;;
  run)
    if [ -n "$DEVICE" ]; then
      exec "$ESPHOME_BIN" run "$YAML" --device "$DEVICE"
    else
      exec "$ESPHOME_BIN" run "$YAML"
    fi
    ;;
esac
