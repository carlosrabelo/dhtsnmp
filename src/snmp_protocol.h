#pragma once

#include <stddef.h>
#include <stdint.h>

struct SnmpSnapshot {
    int32_t temperature;
    int32_t humidity;
    bool sensorValid;
    uint32_t freeHeap;
    uint32_t uptimeTicks;
};

// Processes a single SNMPv1/v2c GetRequest or GetNextRequest packet.
// Writes the GetResponse packet into resp (capacity respCap).
// Returns the response byte length, or 0 if the request is invalid,
// unauthorized, unsupported, or does not fit in respCap.
size_t snmpHandlePacket(const uint8_t* req, size_t reqLen, const char* community,
                        const SnmpSnapshot& snapshot, uint8_t* resp, size_t respCap);

// Supported enterprise placeholder OIDs:
//   1.3.6.1.4.1.99999.1.1.0  temperature (°C; 0 if invalid)
//   1.3.6.1.4.1.99999.1.2.0  humidity (%; 0 if invalid)
//   1.3.6.1.4.1.99999.1.3.0  free heap (bytes)
//   1.3.6.1.4.1.99999.1.4.0  sensor status (1 = valid, 0 = invalid)
