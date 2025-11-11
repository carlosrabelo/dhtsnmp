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
        line="${line#"${line%%[![:space:]]*}"}"
        [[ -z "$line" || "$line" == \#* || "$line" != *=* ]] && continue

        key="${line%%=*}"
        val="${line#*=}"

        key="${key%"${key##*[![:space:]]}"}"
        val="${val#"${val%%[![:space:]]*}"}"
        val="${val%"${val##*[![:space:]]}"}"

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

DEVICE_IP="${DEVICE_IP:-}"
SNMP_COMMUNITY="${SNMP_COMMUNITY:-public}"

OID_DESCR="1.3.6.1.2.1.1.1.0"
OID_UPTIME="1.3.6.1.2.1.1.3.0"
OID_TEMP="1.3.6.1.4.1.99999.1.1.0"
OID_HUM="1.3.6.1.4.1.99999.1.2.0"
OID_HEAP="1.3.6.1.4.1.99999.1.3.0"
OID_STATUS="1.3.6.1.4.1.99999.1.4.0"

if [[ -z "$DEVICE_IP" ]]; then
    echo "DEVICE_IP is empty — set it in .env (e.g. DEVICE_IP=192.168.1.100)"
    exit 1
fi

if ! command -v snmpget >/dev/null 2>&1; then
    echo "snmpget not found. Install it with: sudo apt install snmp"
    exit 1
fi

echo "SNMP $DEVICE_IP (community=$SNMP_COMMUNITY)"
echo "----------------------------------------"

# -O nq: numeric OIDs, quiet (no type prefix). Capture output to preserve exit status.
output="$(snmpget -v2c -c "$SNMP_COMMUNITY" -t 3 -r 2 -O nq "$DEVICE_IP" \
    "$OID_DESCR" \
    "$OID_UPTIME" \
    "$OID_TEMP" \
    "$OID_HUM" \
    "$OID_HEAP" \
    "$OID_STATUS")"

mapfile -t lines <<< "$output"

for line in "${lines[@]}"; do
    oid="${line%% *}"
    value="${line#* }"
    case "$oid" in
        ".$OID_DESCR"|"$OID_DESCR")
            echo "sysDescr:      $value"
            ;;
        ".$OID_UPTIME"|"$OID_UPTIME")
            echo "sysUpTime:     $value"
            ;;
        ".$OID_TEMP"|"$OID_TEMP")
            echo "temperature:   $value °C"
            ;;
        ".$OID_HUM"|"$OID_HUM")
            echo "humidity:      $value %"
            ;;
        ".$OID_HEAP"|"$OID_HEAP")
            echo "free_heap:     $value bytes"
            ;;
        ".$OID_STATUS"|"$OID_STATUS")
            if [[ "$value" == "1" ]]; then
                echo "sensor_status: valid (1)"
            else
                echo "sensor_status: invalid ($value)"
            fi
            ;;
        *)
            echo "$line"
            ;;
    esac
done
