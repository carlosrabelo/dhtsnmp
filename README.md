# dhtsnmp

DHT11 temperature and humidity SNMP agent for ESP8266 boards (ESP-01 and NodeMCU), with optional SSD1306 OLED on NodeMCU, for Zabbix or any SNMPv2c poller.

[![License: GPL v2](https://img.shields.io/badge/License-GPL%20v2-blue.svg)](https://www.gnu.org/licenses/old-licenses/gpl-2.0.en.html)

## Highlights

- One firmware for ESP-01 and NodeMCU (`BOARD=esp01|nodemcuv2`)
- Real-time DHT11 temperature and humidity via lightweight SNMPv2c GET agent (UDP 161)
- Optional SSD1306 OLED on NodeMCU (`ENABLE_OLED=1`) showing IP/MAC, temperature, and humidity
- Periodic non-blocking DHT reads into a cache; SNMP and OLED serve those values
- WiFi STA with automatic reconnection; station MAC printed for AP allowlisting
- Free-heap OID for memory diagnostics

## Prerequisites

### Hardware Requirements

**ESP-01 (1MB flash)**

- ESP8266 ESP-01 module
- DHT11 with external ~4.7kΩ pull-up on the data line to 3.3V
- USB-to-Serial adapter for programming

**NodeMCU / Geekcreit ESP8266 IoT**

- NodeMCU ESP8266 (CH340/CP2102) or Geekcreit IoT board
- DHT11 module (3-pin, onboard pull-up typical)
- Optional: 0.96″ OLED SSD1306 128×64 I2C

### Circuit Connection

**ESP-01**

```
ESP01 GPIO2 ─────[4.7kΩ]───── 3.3V
              │
              └─── DHT11 Data
DHT11 VCC ──────────────────── 3.3V
DHT11 GND ──────────────────── GND
```

**NodeMCU (Geekcreit IoT headers)**

```
OLED GND  ──────────────────── GND
OLED VCC  ──────────────────── 3V3
OLED SCL  ──────────────────── GPIO14
OLED SDA  ──────────────────── GPIO2
DHT11 DAT ──────────────────── GPIO5
DHT11 VCC ──────────────────── 3V3
DHT11 GND ──────────────────── GND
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
make BOARD=esp01 build                    # ESP-01
make BOARD=nodemcuv2 build                # NodeMCU without OLED
make BOARD=nodemcuv2 ENABLE_OLED=1 flash  # NodeMCU with OLED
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
```

### Zabbix

Import [zabbix/zbx_dhtsnmp_snmp.yaml](zabbix/zbx_dhtsnmp_snmp.yaml) (**Zabbix 7.4**):

1. **Data collection → Templates → Import**
2. Create a host with SNMP interface (device IP, port **161**, SNMPv2c)
3. Match community to `SNMP_COMMUNITY` in `.env`
4. Link template **dhtsnmp SNMP**

Item keys: `dhtsnmp.temperature`, `dhtsnmp.humidity`, `dhtsnmp.free_heap`, `dhtsnmp.sysDescr`, `dhtsnmp.sysUpTime`.

Macros: `{$DHTSNMP.TEMP.MAX}`, `{$DHTSNMP.TEMP.MIN}`, `{$DHTSNMP.HUM.MAX}`, `{$DHTSNMP.HEAP.MIN}`, `{$DHTSNMP.NODATA.PERIOD}`.

OIDs are identical for ESP-01 and NodeMCU. `sysDescr` is `dhtsnmp`.

**Firmware limits:** GET only (no walk / GetNext / traps / SNMPv3).

## Configuration

### Board selection

| `BOARD` | `ENABLE_OLED` | PlatformIO env | DHT pin |
|---------|---------------|----------------|---------|
| `esp01` | `0` | `esp01_1m` | GPIO2 |
| `nodemcuv2` | `0` | `nodemcuv2` | GPIO5 |
| `nodemcuv2` | `1` | `nodemcuv2_oled` | GPIO5 |

### Build-time secrets

Set in `.env` (gitignored). Injected via `.make/pio_env_flags.py`.

### Reading interval

Default 60 s in `src/config.h` (`READING_INTERVAL_MS`).

### Serial port

```bash
cp .env.example .env
make detect-port
```

## Project Layout

```
src/             # Firmware source (PlatformIO requires this)
.make/           # PlatformIO wrapper scripts
zabbix/          # Zabbix SNMP template
platformio.ini   # Multi-board env configuration
.env.example     # Port, board, and secrets template
```

## Development

```bash
make build        # Compile firmware (BOARD / ENABLE_OLED from .env or CLI)
make upload       # Upload firmware to the device
make flash        # Compile and upload
make monitor      # Open serial monitor
make detect-port  # Auto-detect board USB port and save to .env
make snmp         # Query SNMP OIDs (needs DEVICE_IP in .env)
make test         # Run unit tests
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
