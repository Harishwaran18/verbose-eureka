// BirdieNet attractor: PIR-triggered bird song with quiet / sing / sleep states.
//
// Quiet for 2 minutes -> sing for up to 10 minutes -> sleep. Motion stops the
// song and resets the quiet timer. Trigger events are logged in 30-second
// buckets and exported in a compact packed 4-bit format.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <DFRobotDFPlayerMini.h>
#include <esp_sleep.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "hci_config.h"
#include "hci_log.h"
#include "hci_net.h"
#include "hci_protocol.h"
#include "hci_sensor.h"
#include "hci_settings.h"

namespace {

HardwareSerial mp3_serial(2);
DFRobotDFPlayerMini player;

hci::TriggerLog log_store;
hci::Net net;
hci::ConfigStore store;
hci::DeviceConfig cfg;
hci::NetworkConfig netcfg;
hci::MotionDetector pir;

enum class BirdieState : uint8_t { Quiet = 0, Singing = 1, Asleep = 2 };

BirdieState state = BirdieState::Quiet;
uint32_t last_motion_ms = 0;
uint32_t sing_started_ms = 0;
uint32_t sleep_started_ms = 0;
uint32_t last_bucket_ms = 0;
uint32_t last_report_ms = 0;
uint32_t last_save_ms = 0;
uint32_t last_heartbeat_ms = 0;
uint32_t seq = 0;
uint8_t trigger_count = 0;
bool prev_motion = false;
bool audio_ready = false;
bool recording_enabled = true;
bool booted_from_sleep = false;

char serial_line[96];
size_t serial_len = 0;

const char* stateName(BirdieState value) {
    switch (value) {
        case BirdieState::Quiet:
            return "quiet";
        case BirdieState::Singing:
            return "singing";
        case BirdieState::Asleep:
            return "sleeping";
    }
    return "unknown";
}

void publishEvent(const char* event) {
    JsonDocument doc;
    doc["device"] = "birdie";
    doc["id"] = cfg.node_id;
    doc["event"] = event;
    doc["state"] = stateName(state);
    doc["epoch"] = net.epoch();
    doc["uptime"] = millis() / 1000;
    char payload[192];
    serializeJson(doc, payload, sizeof(payload));
    net.publish("event", payload);
}

void publishState(bool motion) {
    JsonDocument doc;
    doc["device"] = "birdie";
    doc["id"] = cfg.node_id;
    doc["state"] = stateName(state);
    doc["motion"] = motion;
    doc["triggers"] = trigger_count;
    doc["buckets"] = log_store.recordedBuckets();
    doc["audio"] = audio_ready;
    doc["recording"] = recording_enabled;
    doc["epoch"] = net.epoch();
    doc["uptime"] = millis() / 1000;
    doc["rssi"] = net.rssi();
    doc["fw"] = HCI_VERSION_STRING;
    char payload[384];
    serializeJson(doc, payload, sizeof(payload));
    net.publish("state", payload, true);
}

void publishBucket(uint8_t count, uint32_t epoch) {
    JsonDocument doc;
    doc["device"] = "birdie";
    doc["id"] = cfg.node_id;
    doc["count"] = count;
    doc["epoch"] = epoch;
    doc["bucket"] = epoch / HCI_BUCKET_SECONDS;
    char payload[160];
    serializeJson(doc, payload, sizeof(payload));
    net.publish("buckets", payload);
}

void sendTelemetry() {
    hci::Frame frame;
    frame.type = hci::PacketType::BirdieTelemetry;
    frame.src = cfg.node_id;
    frame.dst = hci::kBroadcastId;
    frame.seq = static_cast<uint16_t>(seq++);
    frame.data1 = static_cast<int16_t>(state);
    frame.data2 = trigger_count;
    frame.uptime_s = millis() / 1000;
    frame.epoch = net.epoch();
    net.broadcastFrame(frame);
}

void startSinging(uint32_t now) {
    state = BirdieState::Singing;
    sing_started_ms = now;
    if (audio_ready) {
        player.loop(HCI_BIRDIE_TRACK);
    }
    digitalWrite(HCI_PIN_STATUS_LED, HIGH);
    publishEvent("sing_start");
}

void stopSinging() {
    if (audio_ready) {
        player.stop();
    }
    digitalWrite(HCI_PIN_STATUS_LED, LOW);
}

void enterDeepSleep() {
    log_store.save();
    publishEvent("sleep");
    stopSinging();
    delay(100);
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(HCI_PIN_PIR), 1);
    esp_deep_sleep_start();
}

void printMenu() {
    Serial.println();
    Serial.println(F("Birdie Manager (BirdieNet 2.x)"));
    Serial.printf("State: %s   Uptime: %lus   RSSI: %d dBm\r\n", stateName(state),
                  static_cast<unsigned long>(millis() / 1000), net.rssi());
    Serial.printf("Log: %lu buckets, window %02u:00-%02u:00\r\n",
                  static_cast<unsigned long>(log_store.recordedBuckets()),
                  cfg.record_start_hour, cfg.record_end_hour);
    Serial.println(F("1. Dump history      2. Clear history    3. Toggle recording"));
    Serial.println(F("4. <hh> set start    5. <hh> set end      6. <hhmmddd|epoch> set clock"));
}

void dumpHistory() {
    static char buffer[12288];
    log_store.dumpPacked(buffer, sizeof(buffer));
    Serial.println(F("================="));
    Serial.println(buffer);
}

void setClock(const char* arg) {
    if (arg == nullptr || *arg == '\0') {
        return;
    }
    time_t now = time(nullptr);
    struct tm current{};
    localtime_r(&now, &current);

    struct tm target{};
    target.tm_year = current.tm_year;
    target.tm_isdst = -1;
    if (strlen(arg) >= 7) {
        target.tm_hour = (arg[0] - '0') * 10 + (arg[1] - '0');
        target.tm_min = (arg[2] - '0') * 10 + (arg[3] - '0');
        const int day_of_year = (arg[4] - '0') * 100 + (arg[5] - '0') * 10 + (arg[6] - '0');
        target.tm_mon = 0;
        target.tm_mday = day_of_year > 0 ? day_of_year : 1;
        time_t value = mktime(&target);
        struct timeval tv{value, 0};
        settimeofday(&tv, nullptr);
        Serial.println(F("Clock updated from hhmmddd"));
    } else {
        const time_t value = static_cast<time_t>(strtoul(arg, nullptr, 10));
        struct timeval tv{value, 0};
        settimeofday(&tv, nullptr);
        Serial.println(F("Clock updated from epoch"));
    }
}

void handleCommand(char* line) {
    switch (line[0]) {
        case '1':
            dumpHistory();
            break;
        case '2':
            log_store.clear();
            Serial.println(F("History cleared"));
            break;
        case '3':
            recording_enabled = !recording_enabled;
            Serial.printf("Recording %s\r\n", recording_enabled ? "enabled" : "disabled");
            break;
        case '4':
            cfg.record_start_hour = static_cast<uint8_t>(atoi(line + 1));
            store.saveDevice(cfg);
            Serial.printf("Start hour = %u\r\n", cfg.record_start_hour);
            break;
        case '5':
            cfg.record_end_hour = static_cast<uint8_t>(atoi(line + 1));
            store.saveDevice(cfg);
            Serial.printf("End hour = %u\r\n", cfg.record_end_hour);
            break;
        case '6':
            setClock(line + 1);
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

    pinMode(HCI_PIN_STATUS_LED, OUTPUT);
    digitalWrite(HCI_PIN_STATUS_LED, LOW);

    store.begin();
    cfg = store.loadDevice();
    netcfg = store.loadNetwork();

    booted_from_sleep = esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED;

    setenv("TZ", HCI_TIMEZONE, 1);
    tzset();

    pir.begin(HCI_PIN_PIR);

    mp3_serial.begin(9600, SERIAL_8N1, HCI_PIN_DFPLAYER_RX, HCI_PIN_DFPLAYER_TX);
    audio_ready = player.begin(mp3_serial, false, true);
    if (audio_ready) {
        player.volume(cfg.volume);
    }

    log_store.begin();

    char hostname[40];
    snprintf(hostname, sizeof(hostname), "birdie-%s-%u", netcfg.site, cfg.node_id);
    char client_id[48];
    snprintf(client_id, sizeof(client_id), "birdie-%s-%u", netcfg.site, cfg.node_id);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "hci/%s/birdie/%u", netcfg.site, cfg.node_id);

    net.beginWifi(netcfg.ssid, netcfg.password, hostname);
    net.beginMqtt(netcfg.mqtt_host, netcfg.mqtt_port, netcfg.mqtt_user, netcfg.mqtt_password,
                  client_id, prefix);
    net.beginEspNow(nullptr);
    net.beginOta(hostname, netcfg.ota_password);

    const uint32_t now = millis();
    last_motion_ms = now;
    last_bucket_ms = now;
    last_report_ms = now;
    last_save_ms = now;
    last_heartbeat_ms = now;

    Serial.printf("\r\nBirdieNet birdie %s (id %u)\r\n", HCI_VERSION_STRING, cfg.node_id);
    Serial.printf("audio=%s boot_from_sleep=%s\r\n", audio_ready ? "ok" : "unavailable",
                  booted_from_sleep ? "yes" : "no");
    printMenu();
    publishEvent("boot");
}

void loop() {
    net.loop();
    net.handleOta();
    pollSerial();

    const uint32_t now = millis();
    const bool motion = pir.update(now);

    if (motion && !prev_motion && trigger_count < 255) {
        ++trigger_count;
    }
    prev_motion = motion;

    switch (state) {
        case BirdieState::Quiet:
            if (motion) {
                last_motion_ms = now;
            }
            if (now - last_motion_ms >= cfg.quiet_ms) {
                startSinging(now);
            }
            break;

        case BirdieState::Singing:
            if (motion) {
                stopSinging();
                last_motion_ms = now;
                state = BirdieState::Quiet;
                publishEvent("sing_stop");
            } else if (now - sing_started_ms >= cfg.sing_ms) {
                stopSinging();
                state = BirdieState::Asleep;
                sleep_started_ms = now;
                publishEvent("sing_timeout");
            }
            break;

        case BirdieState::Asleep:
            if (motion) {
                last_motion_ms = now;
                state = BirdieState::Quiet;
                publishEvent("wake");
            } else if (now - sleep_started_ms >= cfg.sleep_ms) {
                enterDeepSleep();
            }
            break;
    }

    if (now - last_bucket_ms >= HCI_BUCKET_SECONDS * 1000UL) {
        last_bucket_ms += HCI_BUCKET_SECONDS * 1000UL;
        const time_t stamp = time(nullptr);
        if (recording_enabled && stamp > 1600000000) {
            struct tm local{};
            localtime_r(&stamp, &local);
            if (local.tm_hour >= cfg.record_start_hour &&
                local.tm_hour < cfg.record_end_hour) {
                log_store.recordBucket(trigger_count);
                publishBucket(trigger_count, static_cast<uint32_t>(stamp));
            }
        }
        trigger_count = 0;
    }

    if (now - last_save_ms >= HCI_LOG_SAVE_MS) {
        last_save_ms = now;
        if (log_store.dirty()) {
            log_store.save();
        }
    }

    if (now - last_report_ms >= HCI_STATE_REPORT_MS) {
        last_report_ms = now;
        publishState(motion);
        sendTelemetry();
    }

    if (now - last_heartbeat_ms >= HCI_HEARTBEAT_MS) {
        last_heartbeat_ms = now;
        hci::Frame frame;
        frame.type = hci::PacketType::Heartbeat;
        frame.src = cfg.node_id;
        frame.dst = hci::kBroadcastId;
        frame.seq = static_cast<uint16_t>(seq++);
        frame.data1 = static_cast<int16_t>(state);
        frame.data2 = static_cast<int16_t>(net.rssi());
        frame.uptime_s = millis() / 1000;
        frame.epoch = net.epoch();
        net.broadcastFrame(frame);
    }

    delay(20);
}
