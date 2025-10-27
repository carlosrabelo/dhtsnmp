#pragma once

// Board selection comes from platformio.ini build_flags:
//   BOARD_ESP01    — ESP-01 (1MB), DHT on GPIO2
//   BOARD_NODEMCU  — NodeMCU / Geekcreit IoT, DHT on GPIO5
//   USE_OLED       — SSD1306 on NodeMCU only (nodemcuv2_oled)

#if defined(BOARD_ESP01)
#define DHT_PIN 2
#define WIFI_HOSTNAME "dhtsnmp-esp01"
#elif defined(BOARD_NODEMCU)
#define DHT_PIN 5
#define WIFI_HOSTNAME "dhtsnmp"
#ifdef USE_OLED
#define OLED_SDA 2
#define OLED_SCL 14
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDR 0x3C
#endif
#else
#error "No board defined — build with env esp01_1m, nodemcuv2, or nodemcuv2_oled"
#endif

// Sensor schedule (non-blocking). SNMP must keep running between attempts.
#define READING_INTERVAL_MS 60000
#define DHT_WARMUP_MS 2000
#define DHT_RETRY_COUNT 3
#define DHT_RETRY_DELAY_MS 2500  // DHT min sampling gap ~2 s
#define WIFI_TIMEOUT_MS 30000
#define WIFI_RETRY_MS 10000
