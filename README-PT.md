# dhtsnmp

Agente SNMP de temperatura e umidade DHT11/DHT22 para placas ESP8266 (ESP-01 e NodeMCU), com OLED SSD1306 opcional no NodeMCU, para Zabbix ou qualquer poller SNMPv1/v2c.

[![License: GPL v2](https://img.shields.io/badge/License-GPL%20v2-blue.svg)](https://www.gnu.org/licenses/old-licenses/gpl-2.0.en.html)

## Destaques

- Um firmware para ESP-01 e NodeMCU (`BOARD=esp01|nodemcuv2`)
- DHT11 ou DHT22 escolhido em tempo de compilação (`DHT_TYPE=dht11|dht22`)
- Temperatura e umidade em tempo real via agente SNMPv1/v2c GET/GetNext leve (UDP 161)
- OLED SSD1306 opcional no NodeMCU (`ENABLE_OLED=1`) com IP/MAC, temperatura e umidade
- Leituras periódicas não bloqueantes do DHT em cache; invalidadas automaticamente após 3 ciclos consecutivos com falha
- WiFi STA com reconexão automática não bloqueante; MAC da estação impresso para liberação no AP
- OIDs de free-heap e status do sensor para diagnóstico de memória e saúde

## Pré-requisitos

### Requisitos de hardware

**ESP-01 (flash 1MB)**

- Módulo ESP8266 ESP-01
- DHT11 ou DHT22 com pull-up externo ~4.7kΩ na linha de dados para 3.3V
- Adaptador USB-Serial para programação

**NodeMCU / Geekcreit ESP8266 IoT**

- NodeMCU ESP8266 (CH340/CP2102) ou placa Geekcreit IoT
- Módulo DHT11 ou DHT22 (3 pinos, pull-up onboard típico)
- Opcional: OLED SSD1306 0.96″ 128×64 I2C

### Conexão do circuito

**ESP-01**

```
ESP01 GPIO2 ─────[4.7kΩ]───── 3.3V
              │
              └─── DHT Data
DHT VCC ────────────────────── 3.3V
DHT GND ────────────────────── GND
```

**NodeMCU (headers Geekcreit IoT)**

```
OLED GND  ──────────────────── GND
OLED VCC  ──────────────────── 3V3
OLED SCL  ──────────────────── GPIO14
OLED SDA  ──────────────────── GPIO2
DHT DAT ────────────────────── GPIO5
DHT VCC ────────────────────── 3V3
DHT GND ────────────────────── GND
```

### Requisitos de software

- **PlatformIO** — instale com `make install-pio`
- Ferramentas de host opcionais: `snmp` (net-snmp) para testar OIDs

## Instalação

```bash
git clone https://github.com/carlosrabelo/dhtsnmp.git
cd dhtsnmp
cp .env.example .env
```

Edite `.env` (WiFi e community SNMP são embutidos no firmware em tempo de compilação):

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

## Uso

### Compilar e gravar

```bash
make BOARD=esp01 build                              # ESP-01
make BOARD=nodemcuv2 DHT_TYPE=dht22 build           # NodeMCU + DHT22
make BOARD=nodemcuv2 ENABLE_OLED=1 DHT_TYPE=dht22 flash
make monitor
```

O ESP-01 precisa estar em modo de programação no upload. `ENABLE_OLED=1` com `BOARD=esp01` é rejeitado.

### Display OLED (só NodeMCU)

Defina `ENABLE_OLED=1` e recompile. Após o boot o OLED mostra IP (ou MAC se offline), temperatura e umidade. Falhas do sensor mostram uma dica curta de fiação.

### Saída do monitor serial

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

### Testar SNMP

Defina `DEVICE_IP` em `.env` e depois:

```bash
make snmp
```

```bash
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.1.0  # °C
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.2.0  # %
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.3.0  # heap
snmpget -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999.1.4.0  # status (1=válido, 0=inválido)
snmpwalk -v2c -c public 192.168.1.100 1.3.6.1.4.1.99999
```

### Zabbix

Importe [zabbix/zbx_dhtsnmp_snmp.yaml](zabbix/zbx_dhtsnmp_snmp.yaml) (**Zabbix 7.4**):

1. **Data collection → Templates → Import**
2. Crie um host com interface SNMP (IP do dispositivo, porta **161**, SNMPv2c)
3. Use a mesma community de `SNMP_COMMUNITY` no `.env`
4. Associe o template **dhtsnmp SNMP**

Keys: `dhtsnmp.temperature`, `dhtsnmp.humidity`, `dhtsnmp.sensor_status`, `dhtsnmp.free_heap`, `dhtsnmp.sysDescr`, `dhtsnmp.sysUpTime`.

Macros: `{$DHTSNMP.TEMP.MAX}`, `{$DHTSNMP.TEMP.MIN}`, `{$DHTSNMP.HUM.MAX}`, `{$DHTSNMP.HEAP.MIN}`, `{$DHTSNMP.NODATA.PERIOD}`.

Os OIDs são iguais no ESP-01 e no NodeMCU. `sysDescr` é `dhtsnmp`.

**Limites do firmware:** só GET e GetNext (`snmpwalk`) em SNMPv1/v2c (sem SET / traps / SNMPv3).

## Configuração

### Seleção de placa

| `BOARD` | `ENABLE_OLED` | Env PlatformIO | Pino DHT |
|---------|---------------|----------------|----------|
| `esp01` | `0` | `esp01_1m` | GPIO2 |
| `nodemcuv2` | `0` | `nodemcuv2` | GPIO5 |
| `nodemcuv2` | `1` | `nodemcuv2_oled` | GPIO5 |

### Seleção de sensor

| `DHT_TYPE` | Modelo | Faixa temp. (°C) |
|------------|--------|------------------|
| `dht11` | DHT11 | 0 … 50 |
| `dht22` | DHT22 | −40 … 80 |

Defina em `.env` ou na linha de comando do make. O padrão é `dht11`.

### Segredos em tempo de compilação

Defina em `.env` (ignorado pelo git). Injetados via `.make/pio_env_flags.py` diretamente a partir dos valores brutos do `.env`.

### Intervalo de leitura

Padrão 60 s em `src/config.h` (`READING_INTERVAL_MS`). Após 3 ciclos consecutivos com falha (`DHT_MAX_FAILED_CYCLES`), a leitura em cache é invalidada (`sensor_status = 0`).

### Porta serial

```bash
cp .env.example .env
make detect-port
```

## Estrutura do projeto

```
src/             # Código do firmware (exigido pelo PlatformIO)
test/            # Testes unitários nativos (Unity)
.make/           # Scripts wrapper do PlatformIO
zabbix/          # Template SNMP do Zabbix
platformio.ini   # Configuração multi-board e testes nativos
.env.example     # Modelo de portas, placa e segredos
```

## Desenvolvimento

```bash
make build        # Compilar firmware (BOARD / DHT_TYPE / ENABLE_OLED do .env ou CLI)
make upload       # Gravar firmware no dispositivo
make flash        # Compilar e gravar
make monitor      # Abrir monitor serial
make detect-port  # Detectar porta USB e gravar em .env
make snmp         # Consultar OIDs SNMP (precisa DEVICE_IP em .env)
make test         # Executar testes unitários nativos
make check        # Análise estática
make quality      # Análise estática e testes
make deps         # Instalar dependências
make clean        # Remover artefatos de build
make erase        # Apagar flash do dispositivo
make check-pio    # Verificar se o PlatformIO está instalado
make install-pio  # Instalar PlatformIO
```

## Licença

Este projeto está licenciado sob a GNU General Public License v2 — veja [LICENSE](LICENSE) para detalhes.
