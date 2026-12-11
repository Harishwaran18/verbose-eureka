// BirdieNet counter node: two presence channels, directional crossing state
// machine, ESP-NOW responder, MQTT publisher, NVS-persisted count.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "hci_config.h"
#include "hci_net.h"
#include "hci_protocol.h"
#include "hci_sensor.h"
#include "hci_settings.h"

namespace {

hci::Net net;
hci::ConfigStore store;
hci::DeviceConfig cfg;
hci::NetworkConfig netcfg;
hci::CounterSensors sensors;
hci::DirectionalCounter counter;
Preferences count_store;

uint32_t last_report_ms = 0;
uint32_t last_persist_ms = 0;
uint32_t last_heartbeat_ms = 0;
uint32_t seq = 0;
int32_t last_published_count = 0;
bool persist_pending = false;

char serial_line[48];
size_t serial_len = 0;

int batteryMillivolts() {
    const uint32_t mv = analogReadMilliVolts(HCI_PIN_BATTERY);
    return static_cast<int>(static_cast<float>(mv) * HCI_BATTERY_DIVIDER);
}

void persistCount() {
    count_store.putInt("count", counter.count());
    persist_pending = false;
}

void publishState() {
    JsonDocument doc;
    doc["device"] = "node";
    doc["id"] = cfg.node_id;
    doc["count"] = counter.count();
    doc["state"] = hci::DirectionalCounter::stateName(counter.state());
    doc["a"] = sensors.triggered(0);
    doc["b"] = sensors.triggered(1);
    doc["rawA"] = sensors.raw(0);
    doc["rawB"] = sensors.raw(1);
    doc["healthy"] = sensors.healthy();
    doc["battery_mv"] = batteryMillivolts();
    doc["rssi"] = net.rssi();
    doc["epoch"] = net.epoch();
    doc["uptime"] = millis() / 1000;
    doc["fw"] = HCI_VERSION_STRING;
    char payload[384];
    serializeJson(doc, payload, sizeof(payload));
    net.publish("state", payload, true);
}

void publishCross(int32_t count, bool forward) {
    JsonDocument doc;
    doc["device"] = "node";
    doc["id"] = cfg.node_id;
    doc["event"] = "cross";
    doc["direction"] = forward ? "in" : "out";
    doc["count"] = count;
    doc["epoch"] = net.epoch();
    char payload[192];
    serializeJson(doc, payload, sizeof(payload));
    net.publish("event", payload);
}

void sendReply(const uint8_t* mac, hci::PacketType type, int32_t value, int16_t extra) {
    hci::Frame frame;
    frame.type = type;
    frame.src = cfg.node_id;
    frame.dst = 0;  // unicast reply to the base station
    frame.seq = static_cast<uint16_t>(seq++);
    frame.data1 = static_cast<int16_t>(value > 32767 ? 32767 : (value < -32768 ? -32768 : value));
    frame.data2 = extra;
    frame.uptime_s = millis() / 1000;
    frame.epoch = net.epoch();
    net.sendFrame(mac, frame);
}

void onFrame(const uint8_t* mac, const hci::Frame& frame) {
    if (frame.dst != cfg.node_id && frame.dst != hci::kBroadcastId) {
        return;
    }
    switch (frame.type) {
        case hci::PacketType::Discovery:
            sendReply(mac, hci::PacketType::AckDiscovery, counter.count(),
                      sensors.healthy() ? 1 : 0);
            break;
        case hci::PacketType::Count:
            sendReply(mac, hci::PacketType::AckCount, counter.count(),
                      static_cast<int16_t>(batteryMillivolts()));
            break;
        case hci::PacketType::Reset:
            counter.reset();
            last_published_count = counter.count();
            persistCount();
            sendReply(mac, hci::PacketType::AckReset, 0,
                      static_cast<int16_t>(batteryMillivolts()));
            break;
        default:
            break;
    }
}

void printMenu() {
    Serial.println();
    Serial.println(F("Counter Node (BirdieNet 2.x)"));
    Serial.printf("id=%u count=%ld state=%s battery=%dmV\r\n", cfg.node_id,
                  static_cast<long>(counter.count()),
                  hci::DirectionalCounter::stateName(counter.state()), batteryMillivolts());
    Serial.println(F("1. Show count   2. Reset count   3. Recalibrate   4. <id> set node id"));
}

void handleCommand(char* line) {
    switch (line[0]) {
        case '1':
            Serial.printf("count=%ld\r\n", static_cast<long>(counter.count()));
            break;
        case '2':
            counter.reset();
            last_published_count = counter.count();
            persistCount();
            Serial.println(F("Count reset"));
            break;
        case '3':
            sensors.recalibrate();
            Serial.println(F("Sensors recalibrated"));
            break;
        case '4':
            cfg.node_id = static_cast<uint8_t>(atoi(line + 1));
            store.saveDevice(cfg);
            Serial.printf("Node id = %u\r\n", cfg.node_id);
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
    analogSetPinAttenuation(HCI_PIN_BATTERY, ADC_11db);
    pinMode(HCI_PIN_BATTERY, INPUT);

    setenv("TZ", HCI_TIMEZONE, 1);
    tzset();

    count_store.begin("hci-count", false);
    counter.setCount(count_store.getInt("count", 0));

    sensors.setThreshold(cfg.tof_threshold_mm);
    if (!sensors.begin()) {
        Serial.println(F("Sensor init failed; continuing in degraded mode"));
    }

    char hostname[40];
    snprintf(hostname, sizeof(hostname), "node-%s-%u", netcfg.site, cfg.node_id);
    char client_id[48];
    snprintf(client_id, sizeof(client_id), "node-%s-%u", netcfg.site, cfg.node_id);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "hci/%s/nodes/%u", netcfg.site, cfg.node_id);

    net.beginWifi(netcfg.ssid, netcfg.password, hostname);
    net.beginMqtt(netcfg.mqtt_host, netcfg.mqtt_port, netcfg.mqtt_user, netcfg.mqtt_password,
                  client_id, prefix);
    net.beginEspNow(onFrame);
    net.beginOta(hostname, netcfg.ota_password);

    const uint32_t now = millis();
    last_report_ms = now;
    last_persist_ms = now;
    last_heartbeat_ms = now;
    last_published_count = counter.count();

    Serial.printf("\r\nBirdieNet counter node %s (id %u)\r\n", HCI_VERSION_STRING, cfg.node_id);
    printMenu();
}

void loop() {
    net.loop();
    net.handleOta();
    pollSerial();

    const uint32_t now = millis();
    sensors.update(now);
    counter.update(sensors.triggered(0), sensors.triggered(1), now);

    if (counter.count() != last_published_count) {
        const bool forward = counter.count() > last_published_count;
        last_published_count = counter.count();
        publishCross(counter.count(), forward);
        persist_pending = true;
    }

    if (persist_pending && now - last_persist_ms >= 2000) {
        last_persist_ms = now;
        persistCount();
    }

    if (now - last_report_ms >= HCI_COUNT_REPORT_MS) {
        last_report_ms = now;
        publishState();
    }

    if (now - last_heartbeat_ms >= HCI_HEARTBEAT_MS) {
        last_heartbeat_ms = now;
        hci::Frame frame;
        frame.type = hci::PacketType::Heartbeat;
        frame.src = cfg.node_id;
        frame.dst = hci::kBroadcastId;
        frame.seq = static_cast<uint16_t>(seq++);
        frame.data1 = static_cast<int16_t>(counter.count());
        frame.data2 = static_cast<int16_t>(batteryMillivolts());
        frame.uptime_s = millis() / 1000;
        frame.epoch = net.epoch();
        net.broadcastFrame(frame);
    }

    delay(20);
}
