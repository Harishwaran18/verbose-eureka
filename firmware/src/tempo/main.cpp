// BirdieNet tempo indicator: PIR envelope classifier with a six-region
// report that matches the 2005 serial format, plus a slope-based speed score.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>

#include "hci_config.h"
#include "hci_net.h"
#include "hci_protocol.h"
#include "hci_settings.h"

namespace {

hci::Net net;
hci::ConfigStore store;
hci::DeviceConfig cfg;
hci::NetworkConfig netcfg;

float baseline = 0.0f;
uint8_t previous_value = 0;
uint32_t previous_sample_ms = 0;
uint32_t last_sample_ms = 0;
uint32_t last_report_ms = 0;
uint32_t last_heartbeat_ms = 0;
uint32_t seq = 0;
float peak_slope = 0.0f;

uint32_t slow_h = 0;
uint32_t mid_h = 0;
uint32_t fast_h = 0;
uint32_t fast_l = 0;
uint32_t mid_l = 0;
uint32_t slow_l = 0;

char serial_line[48];
size_t serial_len = 0;

uint8_t readValue() {
    return static_cast<uint8_t>(analogRead(HCI_PIN_PIR_ANALOG) >> 4);
}

void calibrate() {
    uint32_t sum = 0;
    const int samples = 400;
    for (int i = 0; i < samples; ++i) {
        sum += analogRead(HCI_PIN_PIR_ANALOG);
        delay(2);
    }
    baseline = static_cast<float>((sum / samples) >> 4);
    previous_value = readValue();
    previous_sample_ms = millis();
    peak_slope = 0.0f;
    Serial.printf("Calibrated baseline to %.1f (8-bit)\r\n", baseline);
}

uint8_t speedScore() {
    float score = peak_slope * 100.0f / 120.0f;
    if (score > 100.0f) {
        score = 100.0f;
    }
    return static_cast<uint8_t>(score);
}

const char* speedBand() {
    const uint8_t score = speedScore();
    if (score >= 66) {
        return "fast";
    }
    if (score >= 33) {
        return "medium";
    }
    return "slow";
}

void resetCounters() {
    slow_h = mid_h = fast_h = fast_l = mid_l = slow_l = 0;
    peak_slope = 0.0f;
}

void publishReport() {
    JsonDocument doc;
    doc["device"] = "tempo";
    doc["id"] = cfg.node_id;
    doc["slowH"] = slow_h;
    doc["midH"] = mid_h;
    doc["fastH"] = fast_h;
    doc["fastL"] = fast_l;
    doc["midL"] = mid_l;
    doc["slowL"] = slow_l;
    doc["speed_score"] = speedScore();
    doc["band"] = speedBand();
    doc["peak_slope"] = static_cast<int>(peak_slope);
    doc["baseline"] = static_cast<int>(baseline);
    doc["epoch"] = net.epoch();
    doc["rssi"] = net.rssi();
    doc["fw"] = HCI_VERSION_STRING;
    char payload[384];
    serializeJson(doc, payload, sizeof(payload));
    net.publish("state", payload, true);

    // Legacy line consumed by the original CloudControl Java bridge.
    Serial.printf("slowH %lu midH %lu fastH %lu fastL %lu midL %lu slowL %lu\r\n",
                  static_cast<unsigned long>(slow_h), static_cast<unsigned long>(mid_h),
                  static_cast<unsigned long>(fast_h), static_cast<unsigned long>(fast_l),
                  static_cast<unsigned long>(mid_l), static_cast<unsigned long>(slow_l));
}

void sendTelemetry() {
    hci::Frame frame;
    frame.type = hci::PacketType::TempoTelemetry;
    frame.src = cfg.node_id;
    frame.dst = hci::kBroadcastId;
    frame.seq = static_cast<uint16_t>(seq++);
    frame.data1 = speedScore();
    frame.data2 = static_cast<int16_t>(fast_h + fast_l);
    frame.uptime_s = millis() / 1000;
    frame.epoch = net.epoch();
    net.broadcastFrame(frame);
}

void printMenu() {
    Serial.println();
    Serial.println(F("Tempo Indicator (BirdieNet 2.x)"));
    Serial.printf("Baseline: %.1f   Band: %s   Score: %u\r\n", baseline, speedBand(),
                  speedScore());
    Serial.println(F("c. Calibrate baseline    m. Menu"));
}

void handleCommand(char* line) {
    switch (line[0]) {
        case 'c':
        case 'C':
            calibrate();
            break;
        default:
            printMenu();
            break;
    }
}

void pollSerial() {
    while (Serial.available() > 0) {
        const char ch = static_cast<char>(Serial.read());
        if (ch == '\r' || ch == '\n') {
            if (serial_len > 0) {
                serial_line[serial_len] = '\0';
                handleCommand(serial_line);
                serial_len = 0;
            }
        } else if (serial_len + 1 < sizeof(serial_line)) {
            serial_line[serial_len++] = ch;
        }
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(50);

    store.begin();
    cfg = store.loadDevice();
    netcfg = store.loadNetwork();

    analogReadResolution(12);
    analogSetPinAttenuation(HCI_PIN_PIR_ANALOG, ADC_11db);
    pinMode(HCI_PIN_PIR_ANALOG, INPUT);

    setenv("TZ", HCI_TIMEZONE, 1);
    tzset();

    char hostname[40];
    snprintf(hostname, sizeof(hostname), "tempo-%s-%u", netcfg.site, cfg.node_id);
    char client_id[48];
    snprintf(client_id, sizeof(client_id), "tempo-%s-%u", netcfg.site, cfg.node_id);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "hci/%s/tempo/%u", netcfg.site, cfg.node_id);

    net.beginWifi(netcfg.ssid, netcfg.password, hostname);
    net.beginMqtt(netcfg.mqtt_host, netcfg.mqtt_port, netcfg.mqtt_user, netcfg.mqtt_password,
                  client_id, prefix);
    net.beginEspNow(nullptr);
    net.beginOta(hostname, netcfg.ota_password);

    calibrate();

    const uint32_t now = millis();
    last_sample_ms = now;
    last_report_ms = now;
    last_heartbeat_ms = now;

    Serial.printf("\r\nBirdieNet tempo %s (id %u)\r\n", HCI_VERSION_STRING, cfg.node_id);
    printMenu();
}

void loop() {
    net.loop();
    net.handleOta();
    pollSerial();

    const uint32_t now = millis();
    if (now - last_sample_ms >= HCI_TEMPO_SAMPLE_MS) {
        last_sample_ms = now;
        const uint8_t value = readValue();
        const int delta = static_cast<int>(value) - static_cast<int>(baseline);
        const int magnitude = abs(delta);

        // Track a slow baseline only while the signal is near it, so a person
        // walking past does not drag the reference along.
        if (magnitude <= HCI_TEMPO_DEADBAND) {
            baseline += HCI_TEMPO_BASELINE_ALPHA * static_cast<float>(delta);
        } else if (delta > 0) {
            if (magnitude >= HCI_TEMPO_BIN3) {
                ++slow_h;
            } else if (magnitude >= HCI_TEMPO_BIN2) {
                ++mid_h;
            } else {
                ++fast_h;
            }
        } else {
            if (magnitude >= HCI_TEMPO_BIN3) {
                ++slow_l;
            } else if (magnitude >= HCI_TEMPO_BIN2) {
                ++mid_l;
            } else {
                ++fast_l;
            }
        }

        const uint32_t dt = now - previous_sample_ms;
        if (dt > 0) {
            const float slope = (static_cast<float>(value) - previous_value) * 1000.0f /
                                static_cast<float>(dt);
            const float magnitude_slope = fabsf(slope);
            if (magnitude_slope > peak_slope) {
                peak_slope = magnitude_slope;
            }
        }
        previous_value = value;
        previous_sample_ms = now;
    }

    if (now - last_report_ms >= HCI_TEMPO_REPORT_MS) {
        last_report_ms = now;
        publishReport();
        sendTelemetry();
        resetCounters();
    }

    if (now - last_heartbeat_ms >= HCI_HEARTBEAT_MS) {
        last_heartbeat_ms = now;
        hci::Frame frame;
        frame.type = hci::PacketType::Heartbeat;
        frame.src = cfg.node_id;
        frame.dst = hci::kBroadcastId;
        frame.seq = static_cast<uint16_t>(seq++);
        frame.data1 = speedScore();
        frame.data2 = static_cast<int16_t>(net.rssi());
        frame.uptime_s = millis() / 1000;
        frame.epoch = net.epoch();
        net.broadcastFrame(frame);
    }

    delay(1);
}
