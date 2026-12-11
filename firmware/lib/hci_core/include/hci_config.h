#pragma once

#include <stddef.h>
#include <stdint.h>

#include "hci_version.h"

// Optional per-site secrets live in firmware/include/secrets.h (git-ignored).
#if defined(__has_include)
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#endif

// ---------------------------------------------------------------- network
#ifndef HCI_SITE_ID
#define HCI_SITE_ID "museum"
#endif
#ifndef HCI_WIFI_SSID
#define HCI_WIFI_SSID "birdienet"
#endif
#ifndef HCI_WIFI_PASSWORD
#define HCI_WIFI_PASSWORD ""
#endif
#ifndef HCI_MQTT_HOST
#define HCI_MQTT_HOST "192.168.1.10"
#endif
#ifndef HCI_MQTT_PORT
#define HCI_MQTT_PORT 1883
#endif
#ifndef HCI_MQTT_USER
#define HCI_MQTT_USER ""
#endif
#ifndef HCI_MQTT_PASSWORD
#define HCI_MQTT_PASSWORD ""
#endif
#ifndef HCI_MQTT_TLS
#define HCI_MQTT_TLS 0
#endif
#ifndef HCI_OTA_PASSWORD
#define HCI_OTA_PASSWORD "birdienet-ota"
#endif
#ifndef HCI_ENABLE_OTA
#define HCI_ENABLE_OTA 1
#endif
#ifndef HCI_TIMEZONE
#define HCI_TIMEZONE "EST5EDT,M3.2.0,M11.1.0"
#endif
#ifndef HCI_ESPNOW_ENCRYPT
#define HCI_ESPNOW_ENCRYPT 0
#endif

// ---------------------------------------------------------------- identity
#ifndef HCI_NODE_ID
#define HCI_NODE_ID 1
#endif
#ifndef HCI_MAX_NODES
#define HCI_MAX_NODES 15
#endif
#ifndef HCI_BROADCAST_ID
#define HCI_BROADCAST_ID 0xFF
#endif

// ---------------------------------------------------------------- pins
// Birdie
#ifndef HCI_PIN_PIR
#define HCI_PIN_PIR 27
#endif
#ifndef HCI_PIN_DFPLAYER_TX
#define HCI_PIN_DFPLAYER_TX 17
#endif
#ifndef HCI_PIN_DFPLAYER_RX
#define HCI_PIN_DFPLAYER_RX 16
#endif
#ifndef HCI_PIN_DFPLAYER_BUSY
#define HCI_PIN_DFPLAYER_BUSY 26
#endif
#ifndef HCI_PIN_STATUS_LED
#define HCI_PIN_STATUS_LED 2
#endif

// Tempo indicator
#ifndef HCI_PIN_PIR_ANALOG
#define HCI_PIN_PIR_ANALOG 34
#endif

// Counter node
#ifndef HCI_PIN_I2C_SDA
#define HCI_PIN_I2C_SDA 21
#endif
#ifndef HCI_PIN_I2C_SCL
#define HCI_PIN_I2C_SCL 22
#endif
#ifndef HCI_PIN_TOF_XSHUT_A
#define HCI_PIN_TOF_XSHUT_A 25
#endif
#ifndef HCI_PIN_TOF_XSHUT_B
#define HCI_PIN_TOF_XSHUT_B 33
#endif
#ifndef HCI_PIN_LDR_A
#define HCI_PIN_LDR_A 34
#endif
#ifndef HCI_PIN_LDR_B
#define HCI_PIN_LDR_B 35
#endif
#ifndef HCI_PIN_BATTERY
#define HCI_PIN_BATTERY 36
#endif
#ifndef HCI_PIN_BUTTON
#define HCI_PIN_BUTTON 0
#endif

// ---------------------------------------------------------------- behaviour
// Attractor: 2 minutes quiet, sing up to 10 minutes, then sleep.
#ifndef HCI_BIRDIE_QUIET_MS
#define HCI_BIRDIE_QUIET_MS 120000UL
#endif
#ifndef HCI_BIRDIE_SING_MS
#define HCI_BIRDIE_SING_MS 600000UL
#endif
#ifndef HCI_BIRDIE_SLEEP_MS
#define HCI_BIRDIE_SLEEP_MS 1800000UL
#endif
#ifndef HCI_BIRDIE_VOLUME
#define HCI_BIRDIE_VOLUME 22
#endif
#ifndef HCI_BIRDIE_TRACK
#define HCI_BIRDIE_TRACK 1
#endif

// Trigger log: 30 s buckets, 10:00-17:00, 3 days (matches the 2005 dataset).
#define HCI_BUCKET_SECONDS 30
#define HCI_BUCKET_MAX 15
#define HCI_RECORD_START_HOUR 10
#define HCI_RECORD_END_HOUR 17
#define HCI_LOG_DAYS 3

// Tempo: PIR envelope bins in 8-bit ADC units, relative to a moving baseline.
#define HCI_TEMPO_SAMPLE_MS 10
#define HCI_TEMPO_REPORT_MS 5000
#define HCI_TEMPO_DEADBAND 3
#define HCI_TEMPO_BIN1 4
#define HCI_TEMPO_BIN2 9
#define HCI_TEMPO_BIN3 15
#define HCI_TEMPO_BASELINE_ALPHA 0.01f

// Counter: debounce and crossing window, matching the 2005 state machine.
#define HCI_TRIGGER_DEBOUNCE 4
#define HCI_CROSS_WINDOW_MS 300
#define HCI_CROSS_HOLD_MS 5000
#ifndef HCI_TOF_THRESHOLD_MM
#define HCI_TOF_THRESHOLD_MM 900
#endif
#ifndef HCI_LDR_SENSITIVITY
#define HCI_LDR_SENSITIVITY 0.10f
#endif
#ifndef HCI_SENSOR_TOF
#define HCI_SENSOR_TOF 0
#endif
#ifndef HCI_BATTERY_DIVIDER
#define HCI_BATTERY_DIVIDER 2.0f
#endif

// Reporting
#define HCI_STATE_REPORT_MS 5000
#define HCI_COUNT_REPORT_MS 10000
#define HCI_HEARTBEAT_MS 60000
#define HCI_LOG_SAVE_MS 300000UL

namespace hci {

constexpr uint8_t kBroadcastId = HCI_BROADCAST_ID;
constexpr uint8_t kMaxNodes = HCI_MAX_NODES;
constexpr uint16_t kBucketSeconds = HCI_BUCKET_SECONDS;
constexpr uint8_t kBucketMax = HCI_BUCKET_MAX;
constexpr uint16_t kRecordStartHour = HCI_RECORD_START_HOUR;
constexpr uint16_t kRecordEndHour = HCI_RECORD_END_HOUR;

}  // namespace hci
