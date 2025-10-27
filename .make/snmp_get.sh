#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck disable=SC1091
[[ -f "$ROOT_DIR/.env" ]] && set -a && source "$ROOT_DIR/.env" && set +a

DEVICE_IP="${DEVICE_IP:-}"
SNMP_COMMUNITY="${SNMP_COMMUNITY:-public}"

OID_TEMP="1.3.6.1.4.1.99999.1.1.0"
OID_HUM="1.3.6.1.4.1.99999.1.2.0"
OID_HEAP="1.3.6.1.4.1.99999.1.3.0"
OID_DESCR="1.3.6.1.2.1.1.1.0"
OID_UPTIME="1.3.6.1.2.1.1.3.0"

if [[ -z "$DEVICE_IP" ]]; then
    echo "DEVICE_IP vazio — defina em .env (ex.: DEVICE_IP=192.168.1.100)"
    exit 1
fi

if ! command -v snmpget >/dev/null 2>&1; then
    echo "snmpget não encontrado. Instale: sudo apt install snmp"
    exit 1
fi

echo "SNMP $DEVICE_IP (community=$SNMP_COMMUNITY)"
echo "----------------------------------------"

# -O nq: numeric OIDs, quiet (= without type). Fail if agent unreachable.
mapfile -t lines < <(snmpget -v2c -c "$SNMP_COMMUNITY" -t 3 -r 2 -O nq "$DEVICE_IP" \
    "$OID_DESCR" \
    "$OID_UPTIME" \
    "$OID_TEMP" \
    "$OID_HUM" \
    "$OID_HEAP")

for line in "${lines[@]}"; do
    oid="${line%% *}"
    value="${line#* }"
    case "$oid" in
        ".$OID_DESCR"|"$OID_DESCR")
            echo "sysDescr:    $value"
            ;;
        ".$OID_UPTIME"|"$OID_UPTIME")
            echo "sysUpTime:   $value"
            ;;
        ".$OID_TEMP"|"$OID_TEMP")
            echo "temperature: $value °C"
            ;;
        ".$OID_HUM"|"$OID_HUM")
            echo "humidity:    $value %"
            ;;
        ".$OID_HEAP"|"$OID_HEAP")
            echo "free_heap:   $value bytes"
            ;;
        *)
            echo "$line"
            ;;
    esac
done
