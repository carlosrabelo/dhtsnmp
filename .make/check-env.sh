#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
ENV_FILE="$ROOT_DIR/.env"

load_dotenv() {
    local file="$1"
    [[ -f "$file" ]] || return 0

    local line key val
    while IFS= read -r line || [[ -n "$line" ]]; do
        line="${line%$'\r'}"
        # Trim leading whitespace
        line="${line#"${line%%[![:space:]]*}"}"
        [[ -z "$line" || "$line" == \#* || "$line" != *=* ]] && continue

        key="${line%%=*}"
        val="${line#*=}"

        # Trim trailing whitespace on key and surrounding whitespace on value
        key="${key%"${key##*[![:space:]]}"}"
        val="${val#"${val%%[![:space:]]*}"}"
        val="${val%"${val##*[![:space:]]}"}"

        # Strip one matching pair of outer quotes
        if [[ ${#val} -ge 2 ]]; then
            if [[ "$val" == \"*\" || "$val" == \'*\' ]]; then
                val="${val:1:${#val}-2}"
            fi
        fi

        [[ "$key" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || continue
        if [[ -z "${!key+x}" ]]; then
            printf -v "$key" '%s' "$val"
        fi
    done < "$file"
}

load_dotenv "$ENV_FILE"

missing=0
for var in WIFI_SSID WIFI_PASSWORD SNMP_COMMUNITY; do
    if [[ -z "${!var:-}" ]]; then
        echo "$var is empty — set it in .env (see .env.example)"
        missing=1
    fi
done

dht_type="${DHT_TYPE:-dht11}"
dht_type="${dht_type,,}"
if [[ "$dht_type" != "dht11" && "$dht_type" != "dht22" ]]; then
    echo "Unsupported DHT_TYPE=$dht_type — supported: dht11, dht22"
    missing=1
fi

if [[ "$missing" -ne 0 ]]; then
    exit 1
fi
