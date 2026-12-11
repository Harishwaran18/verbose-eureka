#include "hci_net.h"

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace hci {
namespace {

Net* g_net = nullptr;

#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
void espNowRecvCb(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    Net::dispatch(info->src_addr, data, len);
}
#else
void espNowRecvCb(const uint8_t* mac, const uint8_t* data, int len) {
    Net::dispatch(mac, data, len);
}
#endif

void espNowSendCb(const uint8_t* mac, esp_now_send_status_t status) {
    (void)mac;
    (void)status;
}

void copyTo(char* dst, size_t cap, const char* src) {
    if (cap == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

}  // namespace

bool Net::beginWifi(const char* ssid, const char* password, const char* hostname) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    if (hostname != nullptr) {
        WiFi.setHostname(hostname);
    }
    WiFi.begin(ssid, password);
    wifi_started_ = true;
    last_wifi_attempt_ = millis();
    return true;
}

void Net::loop() {
    if (wifi_started_ && WiFi.status() != WL_CONNECTED &&
        millis() - last_wifi_attempt_ > 15000) {
        WiFi.reconnect();
        last_wifi_attempt_ = millis();
    }
    if (mqtt_started_) {
        if (mqtt_client_.connected()) {
            mqtt_client_.loop();
        } else {
            ensureMqtt();
        }
    }
}

bool Net::wifiConnected() const {
    return WiFi.status() == WL_CONNECTED;
}

int Net::rssi() const {
    return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
}

bool Net::syncTime(uint32_t timeout_ms) {
    if (!wifiConnected()) {
        return false;
    }
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    const uint32_t start = millis();
    while (millis() - start < timeout_ms) {
        if (time(nullptr) > 1600000000) {
            time_synced_ = true;
            return true;
        }
        delay(200);
    }
    return false;
}

uint32_t Net::epoch() const {
    const time_t now = time(nullptr);
    return now > 0 ? static_cast<uint32_t>(now) : 0;
}

bool Net::beginMqtt(const char* host, uint16_t port, const char* user, const char* password,
                    const char* client_id, const char* topic_prefix) {
    copyTo(client_id_, sizeof(client_id_), client_id);
    copyTo(topic_prefix_, sizeof(topic_prefix_), topic_prefix);
    copyTo(mqtt_user_, sizeof(mqtt_user_), user);
    copyTo(mqtt_pass_, sizeof(mqtt_pass_), password);

    mqtt_client_.setServer(host, port);
    mqtt_client_.setBufferSize(1024);
    mqtt_client_.setKeepAlive(30);
    mqtt_client_.setSocketTimeout(5);
#if HCI_MQTT_TLS
    secure_client_.setInsecure();  // pin a CA in production; see SECURITY.md
    mqtt_client_.setClient(secure_client_);
#else
    mqtt_client_.setClient(plain_client_);
#endif
    mqtt_started_ = true;
    last_mqtt_attempt_ = 0;
    ensureMqtt();
    return true;
}

void Net::ensureMqtt() {
    if (!mqtt_started_ || WiFi.status() != WL_CONNECTED || mqtt_client_.connected()) {
        return;
    }
    if (millis() - last_mqtt_attempt_ < 5000) {
        return;
    }
    last_mqtt_attempt_ = millis();
    if (mqtt_user_[0] != '\0') {
        mqtt_client_.connect(client_id_, mqtt_user_, mqtt_pass_);
    } else {
        mqtt_client_.connect(client_id_);
    }
}

bool Net::mqttConnected() {
    return mqtt_client_.connected();
}

bool Net::publish(const char* suffix, const char* payload, bool retained) {
    if (!mqtt_client_.connected()) {
        return false;
    }
    char topic[128];
    snprintf(topic, sizeof(topic), "%s/%s", topic_prefix_, suffix);
    return mqtt_client_.publish(topic, payload, retained);
}

void Net::setMqttCallback(MqttCallback callback) {
    mqtt_client_.setCallback(callback);
}

bool Net::beginEspNow(FrameHandler handler, uint8_t channel) {
    g_net = this;
    handler_ = handler;
    if (WiFi.getMode() == WIFI_OFF) {
        WiFi.mode(WIFI_STA);
    }
    if (channel != 0) {
        esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    }
    if (esp_now_init() != ESP_OK) {
        return false;
    }
    esp_now_started_ = true;
    esp_now_register_recv_cb(espNowRecvCb);
    esp_now_register_send_cb(espNowSendCb);

    uint8_t broadcast[6];
    memset(broadcast, 0xFF, sizeof(broadcast));
    if (!esp_now_is_peer_exist(broadcast)) {
        esp_now_peer_info_t peer{};
        memcpy(peer.peer_addr, broadcast, sizeof(broadcast));
        peer.channel = channel;
        peer.encrypt = false;
        if (esp_now_add_peer(&peer) != ESP_OK) {
            return false;
        }
    }
    return true;
}

bool Net::ensurePeer(const uint8_t* mac) {
    for (uint8_t i = 0; i < peer_count_; ++i) {
        if (memcmp(peers_[i], mac, 6) == 0) {
            return true;
        }
    }
    if (peer_count_ >= sizeof(peers_) / sizeof(peers_[0])) {
        return false;
    }
    esp_now_peer_info_t peer{};
    memcpy(peer.peer_addr, mac, 6);
    peer.channel = 0;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) {
        return false;
    }
    memcpy(peers_[peer_count_++], mac, 6);
    return true;
}

bool Net::sendFrame(const uint8_t* mac, const Frame& frame) {
    if (!esp_now_started_ || !ensurePeer(mac)) {
        return false;
    }
    uint8_t buffer[kFrameSize];
    const size_t len = encodeFrame(frame, buffer, sizeof(buffer));
    return len == kFrameSize && esp_now_send(mac, buffer, len) == ESP_OK;
}

bool Net::broadcastFrame(const Frame& frame) {
    if (!esp_now_started_) {
        return false;
    }
    uint8_t broadcast[6];
    memset(broadcast, 0xFF, sizeof(broadcast));
    uint8_t buffer[kFrameSize];
    const size_t len = encodeFrame(frame, buffer, sizeof(buffer));
    return len == kFrameSize && esp_now_send(broadcast, buffer, len) == ESP_OK;
}

void Net::dispatch(const uint8_t* mac, const uint8_t* data, int len) {
    if (g_net == nullptr || g_net->handler_ == nullptr || data == nullptr || len < 0) {
        return;
    }
    Frame frame;
    if (decodeFrame(data, static_cast<size_t>(len), frame)) {
        g_net->handler_(mac, frame);
    }
}

void Net::macToString(const uint8_t* mac, char* out, size_t cap) {
    if (out == nullptr || cap < 18 || mac == nullptr) {
        return;
    }
    snprintf(out, cap, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3],
             mac[4], mac[5]);
}

void Net::beginOta(const char* hostname, const char* password) {
#if HCI_ENABLE_OTA
    ArduinoOTA.setHostname(hostname);
    if (password != nullptr && password[0] != '\0') {
        ArduinoOTA.setPassword(password);
    }
    ArduinoOTA.begin();
    ota_started_ = true;
#else
    (void)hostname;
    (void)password;
#endif
}

void Net::handleOta() {
#if HCI_ENABLE_OTA
    if (ota_started_) {
        ArduinoOTA.handle();
    }
#endif
}

}  // namespace hci
