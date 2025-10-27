#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"
./.make/run-pio.sh run --target clean --environment nodemcuv2
./.make/run-pio.sh run --target clean --environment nodemcuv2_oled
