#pragma once

#include <cmath>
#include <stdint.h>

enum class SensorReadError : uint8_t {
    Ok = 0,
    ReadFailed = 1,
    OutOfRange = 2,
};

// Pure validation/rounding helper for DHT readings (no Arduino dependencies).
inline SensorReadError processDhtReading(float rawTemp, float rawHum, bool fixSignBit, int tempMin,
                                         int tempMax, int humMin, int humMax, int& outTemp,
                                         int& outHum, bool* signBitCorrected = nullptr) {
    if (signBitCorrected != nullptr) {
        *signBitCorrected = false;
    }

    if (std::isnan(rawTemp) || std::isnan(rawHum)) {
        return SensorReadError::ReadFailed;
    }

    float t = rawTemp;
    float h = rawHum;

    if (fixSignBit && t < 0.0f) {
        t = -t;
        if (signBitCorrected != nullptr) {
            *signBitCorrected = true;
        }
    }

    const int temperature = static_cast<int>(std::lround(t));
    const int humidity = static_cast<int>(std::lround(h));

    if (temperature < tempMin || temperature > tempMax || humidity < humMin || humidity > humMax) {
        return SensorReadError::OutOfRange;
    }

    outTemp = temperature;
    outHum = humidity;
    return SensorReadError::Ok;
}
