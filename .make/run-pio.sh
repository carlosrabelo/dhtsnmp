#!/usr/bin/env bash
set -euo pipefail

PIO_DEFAULT="$HOME/.platformio/penv/bin/pio"
if [[ -f "$PIO_DEFAULT" ]]; then
    PIO_DIR="$(dirname "$PIO_DEFAULT")"
    export PATH="$PIO_DIR:$PATH"
fi

exec pio "$@"
