#pragma once

#include <Arduino.h>
#include <WiFiUdp.h>

// Minimal SNMPv1/v2c GET-only agent for ESP8266 (UDP 161).
class SnmpAgent {
public:
    void begin(const char* community);
    void setValues(int temperature, int humidity, bool valid);
    void loop();

private:
    WiFiUDP udp_;
    const char* community_ = nullptr;
    int temperature_ = 0;
    int humidity_ = 0;
    bool valid_ = false;

    bool handlePacket(uint8_t* buf, int len, IPAddress remoteIp, uint16_t remotePort);
};

// Enterprise placeholder OIDs (document in README / Zabbix):
//   1.3.6.1.4.1.99999.1.1.0  temperature (°C; 0 if invalid)
//   1.3.6.1.4.1.99999.1.2.0  humidity (%; 0 if invalid)
//   1.3.6.1.4.1.99999.1.3.0  free heap (bytes)
