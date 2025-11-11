#include "snmp_agent.h"

#include <ESP8266WiFi.h>

#include "snmp_protocol.h"

namespace {

constexpr uint16_t kSnmpPort = 161;

}  // namespace

void SnmpAgent::begin(const char* community) {
    community_ = community;
    lastMillis_ = millis();
    uptimeMs_ = 0;
    started_ = (udp_.begin(kSnmpPort) != 0);
    if (started_) {
        Serial.print(F("SNMP agent listening on UDP "));
        Serial.println(kSnmpPort);
    } else {
        Serial.println(F("SNMP agent failed to bind UDP 161"));
    }
}

void SnmpAgent::setValues(int temperature, int humidity, bool valid) {
    temperature_ = temperature;
    humidity_ = humidity;
    valid_ = valid;
}

uint32_t SnmpAgent::updateUptimeTicks() {
    uint32_t now = millis();
    uint32_t delta = now - lastMillis_;
    lastMillis_ = now;
    uptimeMs_ += delta;
    return static_cast<uint32_t>((uptimeMs_ / 10ULL) & 0xFFFFFFFFULL);
}

void SnmpAgent::loop() {
    if (!started_) {
        return;
    }

    // Always advance uptime tracker so 32-bit millis() wrap is never missed.
    uint32_t uptimeTicks = updateUptimeTicks();

    // Drain several pending requests per call so Zabbix multi-OID polls
    // are not delayed by DHT scheduling in the main loop.
    for (int n = 0; n < 4; n++) {
        int packetSize = udp_.parsePacket();
        if (packetSize <= 0) {
            return;
        }
        if (packetSize > static_cast<int>(kRxBufSize)) {
            uint8_t discard[64];
            while (udp_.available() > 0) {
                if (udp_.read(discard, sizeof(discard)) <= 0) {
                    break;
                }
            }
            continue;
        }

        int len = udp_.read(rxBuf_, packetSize);
        if (len <= 0) {
            continue;
        }

        SnmpSnapshot snapshot = {
            temperature_,
            humidity_,
            valid_,
            ESP.getFreeHeap(),
            uptimeTicks,
        };

        size_t respLen =
            snmpHandlePacket(rxBuf_, static_cast<size_t>(len), community_, snapshot, txBuf_,
                             sizeof(txBuf_));
        if (respLen == 0) {
            continue;
        }

        udp_.beginPacket(udp_.remoteIP(), udp_.remotePort());
        udp_.write(txBuf_, respLen);
        udp_.endPacket();
    }
}
