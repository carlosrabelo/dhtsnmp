MAKEFLAGS += --no-print-directory

.DEFAULT_GOAL := help

.PHONY: build check check-pio clean deps detect-port erase flash help install-pio monitor quality snmp test upload

-include .env

UPLOAD_PORT      ?= /dev/ttyUSB0
MONITOR_PORT     ?= /dev/ttyUSB0
MONITOR_SPEED    ?= 115200
UPLOAD_SPEED     ?= 115200
DEVICE_IP        ?=
BOARD            ?= nodemcuv2
ENABLE_OLED      ?= 0
DHT_TYPE         ?= dht11

# Export secrets only when provided on CLI or environment so raw .env values
# (including literal '$') are read directly by .make/pio_env_flags.py.
ifneq ($(filter environment command,$(firstword $(origin WIFI_SSID))),)
export WIFI_SSID
endif
ifneq ($(filter environment command,$(firstword $(origin WIFI_PASSWORD))),)
export WIFI_PASSWORD
endif
ifneq ($(filter environment command,$(firstword $(origin SNMP_COMMUNITY))),)
export SNMP_COMMUNITY
endif

export DHT_TYPE
export UPLOAD_SPEED

SUPPORTED_BOARDS := esp01 nodemcuv2
SUPPORTED_DHT    := dht11 dht22

ifeq ($(filter $(BOARD),$(SUPPORTED_BOARDS)),)
$(error Unsupported BOARD=$(BOARD). Supported: $(SUPPORTED_BOARDS))
endif

ifeq ($(filter $(DHT_TYPE),$(SUPPORTED_DHT)),)
$(error Unsupported DHT_TYPE=$(DHT_TYPE). Supported: $(SUPPORTED_DHT))
endif

ifeq ($(BOARD),esp01)
ifeq ($(ENABLE_OLED),1)
$(error ENABLE_OLED=1 is not supported on BOARD=esp01 (no OLED pins))
endif
BUILD_ENV := esp01_1m
else ifeq ($(ENABLE_OLED),1)
BUILD_ENV := nodemcuv2_oled
else
BUILD_ENV := nodemcuv2
endif

build: check-pio ## Compile firmware (BOARD=esp01|nodemcuv2, DHT_TYPE=dht11|dht22)
	@./.make/check-env.sh
	./.make/run-pio.sh run --environment $(BUILD_ENV)

upload: check-pio ## Upload firmware to device
	@./.make/check-env.sh
	./.make/run-pio.sh run --environment $(BUILD_ENV) --target upload \
	    --upload-port $(UPLOAD_PORT)

flash: build upload ## Compile and upload

monitor: check-pio ## Open serial monitor
	./.make/run-pio.sh device monitor \
	    --port $(MONITOR_PORT) \
	    --baud $(MONITOR_SPEED)

clean: ## Remove build artifacts
	./.make/clean.sh

deps: check-pio ## Install dependencies
	./.make/run-pio.sh pkg install --environment $(BUILD_ENV)

check: check-pio ## Run static analysis
	./.make/run-pio.sh check --environment $(BUILD_ENV)

test: check-pio ## Run unit tests
	./.make/run-pio.sh test --environment native

quality: check test ## Run static analysis and unit tests

erase: check-pio ## Erase device flash memory
	./.make/run-pio.sh run --environment $(BUILD_ENV) --target erase \
	    --upload-port $(UPLOAD_PORT)

detect-port: ## Auto-detect board USB port and save to .env
	@./.make/detect_board.sh

snmp: ## Query temperature/humidity via SNMP (needs DEVICE_IP in .env)
	@./.make/snmp_get.sh

install-pio: ## Install PlatformIO
	@./.make/install-pio.sh

check-pio: ## Verify PlatformIO is installed
	@./.make/check-pio.sh

help: ## Show available targets
	@echo "dhtsnmp - Available targets"
	@echo ""
	@echo "  BOARD=$(BOARD)  ENABLE_OLED=$(ENABLE_OLED)  DHT_TYPE=$(DHT_TYPE)  → env $(BUILD_ENV)"
	@echo ""
	@grep -hE '^[a-zA-Z_-]+:.*## ' $(MAKEFILE_LIST) \
		| sort \
		| awk 'BEGIN {FS = ":.*## "} {printf "  %-15s %s\n", $$1, $$2}'
