#include "oled_ui.h"

#include "config.h"

#ifdef USE_OLED

#include <ESP8266WiFi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

namespace {

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire);
bool ready = false;

// 8x8 WiFi arcs
const uint8_t kIconWifi[] PROGMEM = {
    0x00, 0x3C, 0x42, 0x99, 0x24, 0x18, 0x18, 0x00,
};

// 8x8 WiFi offline
const uint8_t kIconWifiOff[] PROGMEM = {
    0x00, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x00,
};

// 16x16 thermometer
const uint8_t kIconThermo[] PROGMEM = {
    0x01, 0x80, 0x02, 0x40, 0x02, 0x40, 0x02, 0xC0, 0x02, 0x40, 0x02, 0xC0, 0x02, 0x40, 0x02,
    0xC0, 0x02, 0x40, 0x06, 0x60, 0x0C, 0x30, 0x08, 0x10, 0x08, 0x10, 0x0C, 0x30, 0x07, 0xE0,
    0x03, 0xC0,
};

// 16x16 droplet
const uint8_t kIconDrop[] PROGMEM = {
    0x01, 0x80, 0x01, 0x80, 0x03, 0xC0, 0x03, 0xC0, 0x07, 0xE0, 0x07, 0xE0, 0x0F, 0xF0, 0x0F,
    0xF0, 0x1F, 0xF8, 0x1F, 0xF8, 0x1F, 0xF8, 0x1F, 0xF8, 0x0F, 0xF0, 0x07, 0xE0, 0x03, 0xC0,
    0x00, 0x00,
};

int16_t textWidth(const char* text, uint8_t size) {
    return (int16_t)(strlen(text) * 6 * size);
}

void drawCenteredIn(int16_t left, int16_t width, int16_t y, const char* text, uint8_t size) {
    display.setTextSize(size);
    const int16_t w = textWidth(text, size);
    display.setCursor(left + (width - w) / 2, y);
    display.print(text);
}

void drawStatusBar(bool wifiOk, IPAddress ip) {
    display.fillRect(0, 0, SCREEN_WIDTH, 13, SSD1306_BLACK);
    display.drawBitmap(2, 2, wifiOk ? kIconWifi : kIconWifiOff, 8, 8, SSD1306_WHITE);

    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(14, 3);

    if (wifiOk) {
        char ipBuf[16];
        snprintf(ipBuf, sizeof(ipBuf), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        display.print(ipBuf);
    } else {
        // Show station MAC so the board can be allowlisted before association.
        display.print(WiFi.macAddress());
    }

    display.drawFastHLine(0, 13, SCREEN_WIDTH, SSD1306_WHITE);
}

void drawHumidityBar(int16_t x, int16_t y, int16_t w, int humidity) {
    const int16_t h = 6;
    display.drawRoundRect(x, y, w, h, 2, SSD1306_WHITE);
    int fill = (humidity * (w - 4)) / 100;
    if (fill < 0) {
        fill = 0;
    }
    if (fill > w - 4) {
        fill = w - 4;
    }
    if (fill > 0) {
        display.fillRect(x + 2, y + 2, fill, h - 4, SSD1306_WHITE);
    }
}

void drawTempBlock(int temperature) {
    display.drawBitmap(24, 18, kIconThermo, 16, 16, SSD1306_WHITE);

    char num[8];
    snprintf(num, sizeof(num), "%d", temperature);

    // Value + degree ring + C, centered in left half
    const int16_t numW = textWidth(num, 2);
    const int16_t blockW = numW + 10;  // degree + C
    int16_t x = (64 - blockW) / 2;
    if (x < 2) {
        x = 2;
    }

    display.setTextSize(2);
    display.setCursor(x, 38);
    display.print(num);

    const int16_t degX = x + numW + 1;
    display.drawCircle(degX + 2, 40, 2, SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(degX + 6, 38);
    display.print('C');
}

void drawHumBlock(int humidity) {
    display.drawBitmap(88, 18, kIconDrop, 16, 16, SSD1306_WHITE);

    char num[8];
    snprintf(num, sizeof(num), "%d", humidity);

    const int16_t numW = textWidth(num, 2);
    const int16_t blockW = numW + 8;  // space + %
    int16_t x = 64 + (64 - blockW) / 2;
    if (x + blockW > SCREEN_WIDTH - 1) {
        x = SCREEN_WIDTH - 1 - blockW;
    }

    display.setTextSize(2);
    display.setCursor(x, 38);
    display.print(num);
    display.setTextSize(1);
    display.setCursor(x + numW + 2, 38);
    display.print('%');

    drawHumidityBar(70, 55, 52, humidity);
}

void drawSensorPanel(int temperature, int humidity) {
    display.drawFastVLine(64, 16, 40, SSD1306_WHITE);
    drawTempBlock(temperature);
    drawHumBlock(humidity);
}

void drawSensorError() {
    display.drawRoundRect(10, 20, 108, 34, 4, SSD1306_WHITE);
    display.setTextColor(SSD1306_WHITE);
    drawCenteredIn(0, SCREEN_WIDTH, 28, "sensor error", 1);
    drawCenteredIn(0, SCREEN_WIDTH, 42, "check " DHT_MODEL_NAME, 1);
}

}  // namespace

void oledSetup() {
    Wire.begin(OLED_SDA, OLED_SCL);

    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
        Serial.println(F("SSD1306 not found - check wiring and address"));
        ready = false;
        return;
    }

    ready = true;
    display.clearDisplay();
    display.display();
    Serial.println(F("OLED enabled (ENABLE_OLED=1)"));
}

void oledShowSplash(const char* line1, const char* line2) {
    if (!ready) {
        return;
    }

    display.clearDisplay();
    display.drawRoundRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 4, SSD1306_WHITE);
    display.drawRoundRect(2, 2, SCREEN_WIDTH - 4, SCREEN_HEIGHT - 4, 2, SSD1306_WHITE);
    display.setTextColor(SSD1306_WHITE);
    drawCenteredIn(0, SCREEN_WIDTH, 20, line1, 1);
    drawCenteredIn(0, SCREEN_WIDTH, 36, line2, 1);
    display.display();
}

void oledUpdate(bool wifiOk, IPAddress ip, bool sensorOk, int temperature, int humidity) {
    if (!ready) {
        return;
    }

    display.clearDisplay();
    drawStatusBar(wifiOk, ip);

    if (sensorOk) {
        drawSensorPanel(temperature, humidity);
    } else {
        drawSensorError();
    }

    display.display();
}

#else  // !USE_OLED

void oledSetup() {
    Serial.println(F("OLED disabled (set ENABLE_OLED=1 in .env to enable)"));
}

void oledShowSplash(const char*, const char*) {}

void oledUpdate(bool, IPAddress, bool, int, int) {}

#endif
