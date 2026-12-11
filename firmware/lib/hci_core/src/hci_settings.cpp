#include "hci_settings.h"

#include <Preferences.h>
#include <string.h>

namespace hci {
namespace {

template <size_t N>
void copyString(Preferences& prefs, const char* key, char (&out)[N]) {
    const String value = prefs.getString(key, String(out));
    strncpy(out, value.c_str(), N - 1);
    out[N - 1] = '\0';
}

template <size_t N>
void storeString(Preferences& prefs, const char* key, const char (&value)[N]) {
    prefs.putString(key, String(value));
}

}  // namespace

bool ConfigStore::begin() {
    ready_ = true;
    return true;
}

DeviceConfig ConfigStore::loadDevice() const {
    DeviceConfig cfg;
    if (!ready_) {
        return cfg;
    }
    Preferences prefs;
    if (!prefs.begin("hci-dev", true)) {
        return cfg;
    }
    cfg.node_id = prefs.getUChar("node_id", cfg.node_id);
    cfg.tof_threshold_mm = prefs.getUShort("tof_mm", cfg.tof_threshold_mm);
    cfg.volume = prefs.getUChar("volume", cfg.volume);
    cfg.quiet_ms = prefs.getUInt("quiet_ms", cfg.quiet_ms);
    cfg.sing_ms = prefs.getUInt("sing_ms", cfg.sing_ms);
    cfg.sleep_ms = prefs.getUInt("sleep_ms", cfg.sleep_ms);
    cfg.record_start_hour = prefs.getUChar("rec_start", cfg.record_start_hour);
    cfg.record_end_hour = prefs.getUChar("rec_end", cfg.record_end_hour);
    prefs.end();
    return cfg;
}

bool ConfigStore::saveDevice(const DeviceConfig& cfg) {
    Preferences prefs;
    if (!prefs.begin("hci-dev", false)) {
        return false;
    }
    prefs.putUChar("node_id", cfg.node_id);
    prefs.putUShort("tof_mm", cfg.tof_threshold_mm);
    prefs.putUChar("volume", cfg.volume);
    prefs.putUInt("quiet_ms", cfg.quiet_ms);
    prefs.putUInt("sing_ms", cfg.sing_ms);
    prefs.putUInt("sleep_ms", cfg.sleep_ms);
    prefs.putUChar("rec_start", cfg.record_start_hour);
    prefs.putUChar("rec_end", cfg.record_end_hour);
    prefs.end();
    return true;
}

NetworkConfig ConfigStore::loadNetwork() const {
    NetworkConfig net;
    Preferences prefs;
    if (!prefs.begin("hci-net", true)) {
        return net;
    }
    copyString(prefs, "ssid", net.ssid);
    copyString(prefs, "wifi_pass", net.password);
    copyString(prefs, "mqtt_host", net.mqtt_host);
    net.mqtt_port = prefs.getUShort("mqtt_port", net.mqtt_port);
    copyString(prefs, "mqtt_user", net.mqtt_user);
    copyString(prefs, "mqtt_pass", net.mqtt_password);
    copyString(prefs, "site", net.site);
    copyString(prefs, "ota_pass", net.ota_password);
    prefs.end();
    return net;
}

bool ConfigStore::saveNetwork(const NetworkConfig& cfg) {
    Preferences prefs;
    if (!prefs.begin("hci-net", false)) {
        return false;
    }
    storeString(prefs, "ssid", cfg.ssid);
    storeString(prefs, "wifi_pass", cfg.password);
    storeString(prefs, "mqtt_host", cfg.mqtt_host);
    prefs.putUShort("mqtt_port", cfg.mqtt_port);
    storeString(prefs, "mqtt_user", cfg.mqtt_user);
    storeString(prefs, "mqtt_pass", cfg.mqtt_password);
    storeString(prefs, "site", cfg.site);
    storeString(prefs, "ota_pass", cfg.ota_password);
    prefs.end();
    return true;
}

void ConfigStore::factoryReset() {
    Preferences dev;
    if (dev.begin("hci-dev", false)) {
        dev.clear();
        dev.end();
    }
    Preferences net;
    if (net.begin("hci-net", false)) {
        net.clear();
        net.end();
    }
}

}  // namespace hci
