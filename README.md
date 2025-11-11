# dhtsnmp

DHT11/DHT22 temperature and humidity SNMP agent for ESP8266 boards (ESP-01 and NodeMCU), with optional SSD1306 OLED on NodeMCU, for Zabbix or any SNMPv1/v2c poller.

[![License: GPL v2](https://img.shields.io/badge/License-GPL%20v2-blue.svg)](https://www.gnu.org/licenses/old-licenses/gpl-2.0.en.html)

## Highlights

- One firmware for ESP-01 and NodeMCU (`BOARD=esp01|nodemcuv2`)
- DHT11 or DHT22 selected at build time (`DHT_TYPE=dht11|dht22`)
- Real-time temperature and humidity via lightweight SNMPv1/v2c GET/GetNext agent (UDP 161)
- Optional SSD1306 OLED on NodeMCU (`ENABLE_OLED=1`) showing IP/MAC, temperature, and humidity
- Periodic non-blocking DHT reads into a cache; invalidated automatically after 3 consecutive failed cycles
- WiFi STA with non-blocking automatic reconnection; station MAC printed for AP allowlisting
- Free-heap and sensor-status OIDs for memory and health diagnostics

## Prerequisites

### Hardware Requirements

**ESP-01 (1MB flash)**

- ESP8266 ESP-01 module
- DHT11 or DHT22 with external ~4.7kΩ pull-up on the data line to 3.3V
- USB-to-Serial adapter for programming

**NodeMCU / Geekcreit ESP8266 IoT**

- NodeMCU ESP8266 (CH340/CP2102) or Geekcreit IoT board
- DHT11 or DHT22 module (3-pin, onboard pull-up typical)
- Optional: 0.96″ OLED SSD1306 128×64 I2C

### Circuit Connection

**ESP-01**

```
ESP01 GPIO2 ─────[4.7kΩ]───── 3.3V
              │
              └─── DHT Data
DHT VCC ────────────────────── 3.3V
DHT GND ────────────────────── GND
```

**NodeMCU (Geekcreit IoT headers)**

```
OLED GND  ──────────────────── GND
OLED VCC  ──────────────────── 3V3
OLED SCL  ──────────────────── GPIO14
OLED SDA  ──────────────────── GPIO2
DHT DAT ────────────────────── GPIO5
DHT VCC ────────────────────── 3V3
DHT GND ────────────────────── GND
```

### Software Requirements

- **PlatformIO** — install with `make install-pio`
- Optional host tools: `snmp` (net-snmp) to test OIDs

## Installation

```bash
git clone https://github.com/carlosrabelo/dhtsnmp.git
cd dhtsnmp
cp .env.example .env
```

Edit `.env` (WiFi and SNMP community are baked into the firmware at compile time):

```bash
BOARD=nodemcuv2
DHT_TYPE=dht22
ENABLE_OLED=0
WIFI_SSID=your_wifi_ssid
WIFI_PASSWORD=your_wifi_password
SNMP_COMMUNITY=public
```

```bash
make build
```

## Usage

### Build and Upload

```bash
make BOARD=esp01 build                              # ESP-01
make BOARD=nodemcuv2 DHT_TYPE=dht22 build           # NodeMCU + DHT22
make BOARD=nodemcuv2 ENABLE_OLED=1 DHT_TYPE=dht22 flash
make monitor
```

ESP-01 must be in programming mode for upload. `ENABLE_OLED=1` with `BOARD=esp01` is rejected.

### OLED Display (NodeMCU only)

Set `ENABLE_OLED=1` and rebuild. After boot the OLED shows IP (or MAC while offline), temperature, and humidity. Sensor failures show a short wiring hint.

### Serial Monitor Output

```
=== dhtsnmp ===
Board: NodeMCU
Build: OLED enabled
Sensor: DHT22
DHT pin: GPIO5
MAC: AA:BB:CC:DD:EE:FF
Connecting to WiFi...
WiFi connected! IP: 192.168.1.100
```

### Test SNMP

Set `DEVICE_IP` in `.env`, then:

```bash
make snmp
```

```bash
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.1.0  # °C
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.2.0  # %
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.3.0  # heap
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.4.0  # status (1=valid, 0=invalid)
snmpwalk -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999
```

### Zabbix

Import [zabbix/zbx_dhtsnmp_snmp.yaml](zabbix/zbx_dhtsnmp_snmp.yaml) (**Zabbix 7.4**):

1. **Data collection → Templates → Import**
2. Create a host with SNMP interface (device IP, port **161**, SNMPv2c)
3. Match community to `SNMP_COMMUNITY` in `.env`
4. Link template **dhtsnmp SNMP**

Item keys: `dhtsnmp.temperature`, `dhtsnmp.humidity`, `dhtsnmp.sensor_status`, `dhtsnmp.free_heap`, `dhtsnmp.sysDescr`, `dhtsnmp.sysUpTime`.

Macros: `{$DHTSNMP.TEMP.MAX}`, `{$DHTSNMP.TEMP.MIN}`, `{$DHTSNMP.HUM.MAX}`, `{$DHTSNMP.HEAP.MIN}`, `{$DHTSNMP.NODATA.PERIOD}`.

OIDs are identical for ESP-01 and NodeMCU. `sysDescr` is `dhtsnmp`.

**Firmware limits:** GET and GetNext (`snmpwalk`) in SNMPv1/v2c only (no SET / traps / SNMPv3).

## Configuration

### Board selection

| `BOARD` | `ENABLE_OLED` | PlatformIO env | DHT pin |
|---------|---------------|----------------|---------|
| `esp01` | `0` | `esp01_1m` | GPIO2 |
| `nodemcuv2` | `0` | `nodemcuv2` | GPIO5 |
| `nodemcuv2` | `1` | `nodemcuv2_oled` | GPIO5 |

### Sensor selection

| `DHT_TYPE` | Model | Temp range (°C) |
|------------|-------|-----------------|
| `dht11` | DHT11 | 0 … 50 |
| `dht22` | DHT22 | −40 … 80 |

Set in `.env` or on the make command line. Default is `dht11`.

### Build-time secrets

Set in `.env` (gitignored). Injected via `.make/pio_env_flags.py` directly from raw `.env` values.

### Reading interval

Default 60 s in `src/config.h` (`READING_INTERVAL_MS`). After 3 consecutive failed cycles (`DHT_MAX_FAILED_CYCLES`), the cached reading is invalidated (`sensor_status = 0`).

### Serial port

```bash
cp .env.example .env
make detect-port
```

## Project Layout

```
src/             # Firmware source (PlatformIO requires this)
test/            # Native Unity unit tests
.make/           # PlatformIO wrapper scripts
zabbix/          # Zabbix SNMP template
platformio.ini   # Multi-board and native test env configuration
.env.example     # Port, board, and secrets template
```

## Development

```bash
make build        # Compile firmware (BOARD / DHT_TYPE / ENABLE_OLED from .env or CLI)
make upload       # Upload firmware to the device
make flash        # Compile and upload
make monitor      # Open serial monitor
make detect-port  # Auto-detect board USB port and save to .env
make snmp         # Query SNMP OIDs (needs DEVICE_IP in .env)
make test         # Run native unit tests
make check        # Run static analysis
make quality      # Run static analysis and unit tests
make deps         # Install dependencies
make clean        # Remove build artifacts
make erase        # Erase device flash memory
make check-pio    # Verify PlatformIO is installed
make install-pio  # Install PlatformIO
```

## License

This project is licensed under the GNU General Public License v2 — see [LICENSE](LICENSE) for details.
