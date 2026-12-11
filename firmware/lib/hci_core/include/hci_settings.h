#pragma once

#include <stdint.h>

#include "hci_config.h"

namespace hci {

struct DeviceConfig {
    uint8_t node_id = HCI_NODE_ID;
    uint16_t tof_threshold_mm = HCI_TOF_THRESHOLD_MM;
    uint8_t volume = HCI_BIRDIE_VOLUME;
    uint32_t quiet_ms = HCI_BIRDIE_QUIET_MS;
    uint32_t sing_ms = HCI_BIRDIE_SING_MS;
    uint32_t sleep_ms = HCI_BIRDIE_SLEEP_MS;
    uint8_t record_start_hour = HCI_RECORD_START_HOUR;
    uint8_t record_end_hour = HCI_RECORD_END_HOUR;
};

struct NetworkConfig {
    char ssid[33] = HCI_WIFI_SSID;
    char password[65] = HCI_WIFI_PASSWORD;
    char mqtt_host[64] = HCI_MQTT_HOST;
    uint16_t mqtt_port = HCI_MQTT_PORT;
    char mqtt_user[32] = HCI_MQTT_USER;
    char mqtt_password[64] = HCI_MQTT_PASSWORD;
    char site[24] = HCI_SITE_ID;
    char ota_password[32] = HCI_OTA_PASSWORD;
};

// NVS-backed configuration. Values fall back to the compile-time defaults in
// hci_config.h (and secrets.h) when no override has been stored.
class ConfigStore {
  public:
    bool begin();
    DeviceConfig loadDevice() const;
    bool saveDevice(const DeviceConfig& cfg);
    NetworkConfig loadNetwork() const;
    bool saveNetwork(const NetworkConfig& cfg);
    void factoryReset();

  private:
    bool ready_ = false;
};

}  // namespace hci
