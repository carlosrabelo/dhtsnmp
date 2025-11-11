#include <ESP8266WiFi.h>
#include <DHTesp.h>

#include "config.h"
#include "oled_ui.h"
#include "sensor_logic.h"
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
static SensorReadError lastSensorError = SensorReadError::Ok;
static uint8_t consecutiveFailedCycles = 0;
static bool cycleSucceeded = false;

static SensorState sensorState = SENSOR_IDLE;
static uint8_t sensorAttempt = 0;
static unsigned long sensorAnchorMs = 0;
static unsigned long sensorDelayMs = 0;
static unsigned long lastWifiAttemptMs = 0;

static void updateDisplay() {
    const bool wifiOk = (WiFi.status() == WL_CONNECTED);
    oledUpdate(wifiOk, WiFi.localIP(), sensorValid, cachedTemp, cachedHumidity);
}

static void connectToWiFi() {
    Serial.println("Connecting to WiFi...");
    Serial.print("SSID: ");
    Serial.println(WIFI_SSID);

    const String mac = WiFi.macAddress();
    oledShowSplash("WiFi MAC", mac.c_str());

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if ((unsigned long)(millis() - startAttempt) > WIFI_TIMEOUT_MS) {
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
    Serial.print("Signal strength: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
    updateDisplay();
}

static void ensureWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiConnected) {
            wifiConnected = true;
            Serial.print("WiFi reconnected! IP: ");
            Serial.println(WiFi.localIP());
            Serial.print("Signal strength: ");
            Serial.print(WiFi.RSSI());
            Serial.println(" dBm");
            updateDisplay();
        }
        return;
    }

    if (wifiConnected) {
        wifiConnected = false;
        Serial.println("WiFi disconnected");
        updateDisplay();
    }

    unsigned long now = millis();
    if ((unsigned long)(now - lastWifiAttemptMs) < WIFI_RETRY_MS) {
        return;
    }
    lastWifiAttemptMs = now;
    Serial.println("Retrying WiFi...");
    WiFi.reconnect();
}

#if defined(SENSOR_DHT22)
static constexpr DHTesp::DHT_MODEL_t kDhtModel = DHTesp::DHT22;
#else
static constexpr DHTesp::DHT_MODEL_t kDhtModel = DHTesp::DHT11;
#endif

static void scheduleSensor(unsigned long delayMs) {
    sensorAnchorMs = millis();
    sensorDelayMs = delayMs;
}

// One short bus transaction. Safe between SNMP polls.
static bool tryReadOnce() {
    TempAndHumidity values = dht.getTempAndHumidity();
    if (dht.getStatus() != DHTesp::ERROR_NONE) {
        lastSensorError = SensorReadError::ReadFailed;
        Serial.print(DHT_MODEL_NAME);
        Serial.print(" error: ");
        Serial.println(dht.getStatusString());
        return false;
    }

    float t = values.temperature;
    float h = values.humidity;
    int temperature = 0;
    int humidity = 0;
    bool signCorrected = false;

    SensorReadError err =
        processDhtReading(t, h, DHT_FIX_SIGN_BIT != 0, DHT_TEMP_MIN, DHT_TEMP_MAX, DHT_HUM_MIN,
                          DHT_HUM_MAX, temperature, humidity, &signCorrected);

    if (err == SensorReadError::ReadFailed) {
        lastSensorError = err;
        Serial.print(DHT_MODEL_NAME);
        Serial.println(" error: NaN");
        return false;
    }

    if (signCorrected) {
        Serial.print(DHT_MODEL_NAME);
        Serial.print(" sign-bit noise, correcting ");
        Serial.print(t);
        Serial.print(" -> ");
        Serial.println(-t);
    }

    Serial.print("DHT raw: t=");
    Serial.print(signCorrected ? -t : t, 1);
    Serial.print("C h=");
    Serial.print(h, 1);
    Serial.println("%");

    if (err == SensorReadError::OutOfRange) {
        lastSensorError = err;
        Serial.print(DHT_MODEL_NAME);
        Serial.print(" error: out of range t=");
        Serial.print(t, 1);
        Serial.print(" h=");
        Serial.println(h, 1);
        return false;
    }

    cachedTemp = temperature;
    cachedHumidity = humidity;
    sensorValid = true;
    cycleSucceeded = true;
    consecutiveFailedCycles = 0;
    lastSensorError = SensorReadError::Ok;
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
    if (!cycleSucceeded) {
        if (consecutiveFailedCycles < 255) {
            consecutiveFailedCycles++;
        }
        if (consecutiveFailedCycles >= DHT_MAX_FAILED_CYCLES && sensorValid) {
            sensorValid = false;
            cachedTemp = 0;
            cachedHumidity = 0;
            snmp.setValues(cachedTemp, cachedHumidity, sensorValid);
            updateDisplay();
            Serial.println("Sensor marked invalid after consecutive failures");
        }
    }

    sensorState = SENSOR_IDLE;
    sensorAttempt = 0;
    scheduleSensor(READING_INTERVAL_MS);

    Serial.print("Free heap: ");
    Serial.println(ESP.getFreeHeap());
    Serial.print("Sensor valid: ");
    Serial.println(sensorValid ? "yes" : "no");
    Serial.print("Last sensor error: ");
    Serial.println(static_cast<uint8_t>(lastSensorError));
    Serial.print("Failed cycles: ");
    Serial.println(consecutiveFailedCycles);
    Serial.print("Next DHT in ");
    Serial.print(READING_INTERVAL_MS / 1000);
    Serial.println("s");
}

static void startSensorCycle() {
    Serial.print("--- Reading ");
    Serial.print(DHT_MODEL_NAME);
    Serial.println(" sensor ---");
    sensorAttempt = 1;
    cycleSucceeded = false;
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
    scheduleSensor(DHT_RETRY_DELAY_MS);
}

static void serviceSensor() {
    unsigned long now = millis();
    if ((unsigned long)(now - sensorAnchorMs) < sensorDelayMs) {
        return;
    }

    if (sensorState == SENSOR_IDLE) {
        startSensorCycle();
        return;
    }

    // SENSOR_WAIT_RETRY: do not block — only act when delay elapsed.
    sensorAttempt++;
    Serial.print("DHT retry ");
    Serial.print(sensorAttempt);
    Serial.print('/');
    Serial.println(DHT_RETRY_COUNT);

    if (tryReadOnce() || sensorAttempt >= DHT_RETRY_COUNT) {
        finishSensorCycle();
        return;
    }

    scheduleSensor(DHT_RETRY_DELAY_MS);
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
    Serial.print("Sensor: ");
    Serial.println(DHT_MODEL_NAME);
    Serial.print("DHT pin: GPIO");
    Serial.println(DHT_PIN);
    Serial.print("Free heap: ");
    Serial.println(ESP.getFreeHeap());

    oledSetup();
    oledShowSplash("dhtsnmp", "starting...");

    dht.setup(DHT_PIN, kDhtModel);

    // Configure WiFi once; persistent(false) avoids wearing flash on every boot.
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.hostname(WIFI_HOSTNAME);
    WiFi.setAutoReconnect(true);
    Serial.print("MAC: ");
    Serial.println(WiFi.macAddress());

    connectToWiFi();
    lastWifiAttemptMs = millis();

    snmp.begin(SNMP_COMMUNITY);
    snmp.setValues(cachedTemp, cachedHumidity, sensorValid);
    updateDisplay();

    // First sample after DHT warm-up; SNMP still answers in the meantime.
    sensorState = SENSOR_IDLE;
    sensorAttempt = 0;
    scheduleSensor(DHT_WARMUP_MS);
}

void loop() {
    // SNMP first: Zabbix polls must not wait on DHT retries or WiFi reconnects.
    snmp.loop();

    ensureWiFi();
    serviceSensor();

    delay(1);
}
