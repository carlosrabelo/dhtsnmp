#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"

./.make/run-pio.sh run --target clean --environment esp01_1m
./.make/run-pio.sh run --target clean --environment nodemcuv2
./.make/run-pio.sh run --target clean --environment nodemcuv2_oled

if [[ -d .pio/build/native ]]; then
    ./.make/run-pio.sh run --target clean --environment native
fi
