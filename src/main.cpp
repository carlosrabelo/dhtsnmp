#include <ESP8266WiFi.h>
#include <DHTesp.h>

#include "config.h"
#include "oled_ui.h"
#include "snmp_agent.h"

#ifndef WIFI_SSID
#error "WIFI_SSID not defined — set it in .env and rebuild"
#endif
#ifndef WIFI_PASSWORD
#error "WIFI_PASSWORD not defined — set it in .env and rebuild"
#endif
#ifndef SNMP_COMMUNITY
#error "SNMP_COMMUNITY not defined — set it in .env and rebuild"
#endif

enum SensorState : uint8_t {
    SENSOR_IDLE = 0,
    SENSOR_WAIT_RETRY,
};

static SnmpAgent snmp;
static DHTesp dht;
static bool wifiConnected = false;

static int cachedTemp = 0;
static int cachedHumidity = 0;
static bool sensorValid = false;
static int lastSensorError = 0;  // 0=ok, 1=read, 2=range

static SensorState sensorState = SENSOR_IDLE;
static uint8_t sensorAttempt = 0;
static unsigned long nextSensorActionMs = 0;
static unsigned long lastWifiAttemptMs = 0;

static void updateDisplay() {
    const bool wifiOk = (WiFi.status() == WL_CONNECTED);
    oledUpdate(wifiOk, WiFi.localIP(), sensorValid, cachedTemp, cachedHumidity);
}

static void connectToWiFi() {
    Serial.println("Connecting to WiFi...");
    Serial.print("SSID: ");
    Serial.println(WIFI_SSID);

    WiFi.mode(WIFI_STA);
    WiFi.hostname(WIFI_HOSTNAME);
    WiFi.setAutoReconnect(true);
    WiFi.persistent(true);

    const String mac = WiFi.macAddress();
    Serial.print("MAC: ");
    Serial.println(mac);
    oledShowSplash("WiFi MAC", mac.c_str());

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED) {
        // Keep answering SNMP while associating (best-effort).
        snmp.loop();
        if (millis() - startAttempt > WIFI_TIMEOUT_MS) {
            Serial.println("WiFi connection timeout!");
            wifiConnected = false;
            updateDisplay();
            return;
        }
        Serial.print(".");
        delay(100);
    }

    wifiConnected = true;
    Serial.println();
    Serial.print("WiFi connected! IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("MAC: ");
    Serial.println(WiFi.macAddress());
    Serial.print("Signal strength: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
    updateDisplay();
}

static void ensureWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiConnected) {
            wifiConnected = true;
            updateDisplay();
        }
        return;
    }

    if (wifiConnected) {
        wifiConnected = false;
        updateDisplay();
    }

    unsigned long now = millis();
    if (now - lastWifiAttemptMs < WIFI_RETRY_MS) {
        return;
    }
    lastWifiAttemptMs = now;
    connectToWiFi();
}

// One short bus transaction. Safe between SNMP polls.
static bool tryReadOnce() {
    TempAndHumidity values = dht.getTempAndHumidity();
    if (dht.getStatus() != DHTesp::ERROR_NONE) {
        lastSensorError = 1;
        Serial.print("DHT11 error: ");
        Serial.println(dht.getStatusString());
        return false;
    }

    float t = values.temperature;
    float h = values.humidity;
    if (isnan(h) || isnan(t)) {
        lastSensorError = 1;
        Serial.println("DHT11 error: NaN");
        return false;
    }

    // DHT11 on this kit cannot report below 0°C. DHTesp/Adafruit treat a
    // noisy low-byte bit as a sign flag and invert ~20°C into ~-20°C.
    if (t < 0.0f) {
        Serial.print("DHT11 sign-bit noise, correcting ");
        Serial.print(t);
        Serial.print(" -> ");
        t = -t;
        Serial.println(t);
    }

    int temperature = (int)round(t);
    int humidity = (int)round(h);

    Serial.print("DHT raw: t=");
    Serial.print(t, 1);
    Serial.print("C h=");
    Serial.print(h, 1);
    Serial.println("%");

    if (temperature < 0 || temperature > 50 || humidity < 0 || humidity > 100) {
        lastSensorError = 2;
        Serial.print("DHT11 error: out of range temp=");
        Serial.print(temperature);
        Serial.print(" hum=");
        Serial.println(humidity);
        return false;
    }

    cachedTemp = temperature;
    cachedHumidity = humidity;
    sensorValid = true;
    lastSensorError = 0;
    snmp.setValues(cachedTemp, cachedHumidity, sensorValid);
    updateDisplay();

    Serial.print("Cached: ");
    Serial.print(cachedTemp);
    Serial.print("C / ");
    Serial.print(cachedHumidity);
    Serial.println("%");
    return true;
}

static void finishSensorCycle() {
    sensorState = SENSOR_IDLE;
    sensorAttempt = 0;
    nextSensorActionMs = millis() + READING_INTERVAL_MS;

    Serial.print("Free heap: ");
    Serial.println(ESP.getFreeHeap());
    Serial.print("Sensor valid: ");
    Serial.println(sensorValid ? "yes" : "no");
    Serial.print("Last sensor error: ");
    Serial.println(lastSensorError);
    Serial.print("Next DHT in ");
    Serial.print(READING_INTERVAL_MS / 1000);
    Serial.println("s");
}

static void startSensorCycle() {
    Serial.println("--- Reading DHT11 sensor ---");
    sensorAttempt = 1;
    sensorState = SENSOR_IDLE;

    if (tryReadOnce()) {
        finishSensorCycle();
        return;
    }

    if (sensorAttempt >= DHT_RETRY_COUNT) {
        finishSensorCycle();
        return;
    }

    sensorState = SENSOR_WAIT_RETRY;
    nextSensorActionMs = millis() + DHT_RETRY_DELAY_MS;
}

static void serviceSensor() {
    unsigned long now = millis();

    if (sensorState == SENSOR_IDLE) {
        if ((long)(now - nextSensorActionMs) < 0) {
            return;
        }
        startSensorCycle();
        return;
    }

    // SENSOR_WAIT_RETRY: do not block — only act when delay elapsed.
    if ((long)(now - nextSensorActionMs) < 0) {
        return;
    }

    sensorAttempt++;
    Serial.print("DHT retry ");
    Serial.print(sensorAttempt);
    Serial.print('/');
    Serial.println(DHT_RETRY_COUNT);

    if (tryReadOnce() || sensorAttempt >= DHT_RETRY_COUNT) {
        finishSensorCycle();
        return;
    }

    nextSensorActionMs = millis() + DHT_RETRY_DELAY_MS;
}

void setup() {
    Serial.begin(115200);
    delay(100);

    Serial.println();
    Serial.println("=== dhtsnmp ===");
#if defined(BOARD_ESP01)
    Serial.println("Board: ESP-01");
#elif defined(BOARD_NODEMCU)
    Serial.println("Board: NodeMCU");
#endif
#ifdef USE_OLED
    Serial.println("Build: OLED enabled");
#else
    Serial.println("Build: OLED disabled");
#endif
    Serial.print("DHT pin: GPIO");
    Serial.println(DHT_PIN);
    Serial.print("Free heap: ");
    Serial.println(ESP.getFreeHeap());

    oledSetup();
    oledShowSplash("dhtsnmp", "starting...");

    dht.setup(DHT_PIN, DHTesp::DHT11);

    // Station MAC is available after WIFI_STA; needed for AP MAC filtering.
    WiFi.mode(WIFI_STA);
    Serial.print("MAC: ");
    Serial.println(WiFi.macAddress());

    connectToWiFi();
    lastWifiAttemptMs = millis();

    snmp.begin(SNMP_COMMUNITY);
    snmp.setValues(cachedTemp, cachedHumidity, sensorValid);
    updateDisplay();

    // First sample after DHT warm-up; SNMP still answers in the meantime.
    nextSensorActionMs = millis() + DHT_WARMUP_MS;
    sensorState = SENSOR_IDLE;
    sensorAttempt = 0;
}

void loop() {
    // SNMP first: Zabbix polls must not wait on DHT retries.
    snmp.loop();

    ensureWiFi();
    serviceSensor();

    delay(1);
}
