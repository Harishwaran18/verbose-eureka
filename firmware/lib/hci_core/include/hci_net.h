#pragma once

#include <stddef.h>
#include <stdint.h>

#include <PubSubClient.h>
#include <WiFiClient.h>
#if HCI_MQTT_TLS
#include <WiFiClientSecure.h>
#endif

#include "hci_config.h"
#include "hci_protocol.h"

namespace hci {

using FrameHandler = void (*)(const uint8_t* src_mac, const Frame& frame);
using MqttCallback = void (*)(char* topic, uint8_t* payload, unsigned int length);

// Wi-Fi + MQTT + ESP-NOW + OTA in one small, non-blocking helper.
class Net {
  public:
    bool beginWifi(const char* ssid, const char* password, const char* hostname);
    void loop();
    bool wifiConnected() const;
    int rssi() const;

    bool syncTime(uint32_t timeout_ms = 15000);
    bool timeSynced() const { return time_synced_; }
    uint32_t epoch() const;

    bool beginMqtt(const char* host, uint16_t port, const char* user, const char* password,
                   const char* client_id, const char* topic_prefix);
    bool mqttConnected();
    bool publish(const char* suffix, const char* payload, bool retained = false);
    void setMqttCallback(MqttCallback callback);
    const char* topicPrefix() const { return topic_prefix_; }

    bool beginEspNow(FrameHandler handler, uint8_t channel = 0);
    bool sendFrame(const uint8_t* mac, const Frame& frame);
    bool broadcastFrame(const Frame& frame);
    static void macToString(const uint8_t* mac, char* out, size_t cap);

    void beginOta(const char* hostname, const char* password);
    void handleOta();

    // Called by the ESP-NOW trampoline; exposed so the callback signature can
    // be adapted per Arduino core version.
    static void dispatch(const uint8_t* mac, const uint8_t* data, int len);

  private:
    void ensureMqtt();
    bool ensurePeer(const uint8_t* mac);

    WiFiClient plain_client_;
#if HCI_MQTT_TLS
    WiFiClientSecure secure_client_;
#endif
    PubSubClient mqtt_client_;

    bool wifi_started_ = false;
    bool mqtt_started_ = false;
    bool ota_started_ = false;
    bool time_synced_ = false;
    uint32_t last_wifi_attempt_ = 0;
    uint32_t last_mqtt_attempt_ = 0;

    char topic_prefix_[64] = {0};
    char client_id_[48] = {0};
    char mqtt_user_[32] = {0};
    char mqtt_pass_[64] = {0};

    FrameHandler handler_ = nullptr;
    uint8_t peers_[8][6] = {{0}};
    uint8_t peer_count_ = 0;
    bool esp_now_started_ = false;
};

}  // namespace hci
