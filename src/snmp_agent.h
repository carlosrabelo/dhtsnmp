#pragma once

#include <Arduino.h>
#include <WiFiUdp.h>

// Lightweight SNMPv1/v2c GET and GETNEXT agent for ESP8266 (UDP 161).
class SnmpAgent {
public:
    void begin(const char* community);
    void setValues(int temperature, int humidity, bool valid);
    void loop();

private:
    static constexpr size_t kRxBufSize = 512;
    static constexpr size_t kTxBufSize = 512;

    WiFiUDP udp_;
    const char* community_ = nullptr;
    int temperature_ = 0;
    int humidity_ = 0;
    bool valid_ = false;
    bool started_ = false;

    uint32_t lastMillis_ = 0;
    uint64_t uptimeMs_ = 0;

    // Kept off the ESP8266 4 KB task stack.
    uint8_t rxBuf_[kRxBufSize];
    uint8_t txBuf_[kTxBufSize];

    uint32_t updateUptimeTicks();
};

// Enterprise placeholder OIDs (document in README / Zabbix):
//   1.3.6.1.4.1.99999.1.1.0  temperature (°C; 0 if invalid)
//   1.3.6.1.4.1.99999.1.2.0  humidity (%; 0 if invalid)
//   1.3.6.1.4.1.99999.1.3.0  free heap (bytes)
//   1.3.6.1.4.1.99999.1.4.0  sensor status (1 = valid, 0 = invalid)
