#pragma once

#include <Arduino.h>
#include <IPAddress.h>

void oledSetup();
void oledShowSplash(const char* line1, const char* line2);
void oledUpdate(bool wifiOk, IPAddress ip, bool sensorOk, int temperature, int humidity);
