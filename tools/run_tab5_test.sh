#!/usr/bin/env bash
# Host tests for the Tab5 wording, label placement and battery level.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN="$(mktemp -d)/test_tab5"
c++ -std=c++20 -Wall -Wextra -Werror -o "$BIN" tools/test_tab5.cpp
exec "$BIN"
