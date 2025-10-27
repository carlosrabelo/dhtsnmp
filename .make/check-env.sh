#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck disable=SC1091
[[ -f "$ROOT_DIR/.env" ]] && set -a && source "$ROOT_DIR/.env" && set +a

missing=0
for var in WIFI_SSID WIFI_PASSWORD SNMP_COMMUNITY; do
    if [[ -z "${!var:-}" ]]; then
        echo "$var vazio — defina em .env (veja .env.example)"
        missing=1
    fi
done

if [[ "$missing" -ne 0 ]]; then
    exit 1
fi
