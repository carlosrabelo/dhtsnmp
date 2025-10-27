MAKEFLAGS += --no-print-directory

.DEFAULT_GOAL := help

.PHONY: build check check-pio clean deps detect-port erase flash help install-pio monitor quality snmp test upload

-include .env

UPLOAD_PORT      ?= /dev/ttyUSB0
MONITOR_PORT     ?= /dev/ttyUSB0
MONITOR_SPEED    ?= 115200
UPLOAD_SPEED     ?= 115200
SNMP_COMMUNITY   ?= public
DEVICE_IP        ?=
BOARD            ?= nodemcuv2
ENABLE_OLED      ?= 0

# Exported so PlatformIO / .make/pio_env_flags.py can read them.
export WIFI_SSID
export WIFI_PASSWORD
export SNMP_COMMUNITY

SUPPORTED_BOARDS := esp01 nodemcuv2

ifeq ($(filter $(BOARD),$(SUPPORTED_BOARDS)),)
$(error Unsupported BOARD=$(BOARD). Supported: $(SUPPORTED_BOARDS))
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

build: check-pio ## Compile firmware (BOARD=esp01|nodemcuv2)
	@./.make/check-env.sh
	./.make/run-pio.sh run --environment $(BUILD_ENV)

upload: check-pio ## Upload firmware to device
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
	./.make/run-pio.sh test --environment $(BUILD_ENV)

quality: check test ## Run static analysis and unit tests

erase: check-pio ## Erase device flash memory
	./.make/run-pio.sh run --environment $(BUILD_ENV) --target erase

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
	@echo "  BOARD=$(BOARD)  ENABLE_OLED=$(ENABLE_OLED)  → env $(BUILD_ENV)"
	@echo ""
	@grep -hE '^[a-zA-Z_-]+:.*## ' $(MAKEFILE_LIST) \
		| sort \
		| awk 'BEGIN {FS = ":.*## "} {printf "  %-15s %s\n", $$1, $$2}'
