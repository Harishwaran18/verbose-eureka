// BirdieNet base station: ESP-NOW collector, MQTT bridge, HTTP JSON API.
// Keeps the 2005 discovery / count / reset workflow and adds a small web UI.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <stdlib.h>
#include <string.h>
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
WebServer server(80);

struct NodeInfo {
    bool seen = false;
    bool alive = false;
    uint32_t last_seen_ms = 0;
    int32_t count = 0;
    int16_t battery_mv = 0;
    char mac[18] = {0};
};

NodeInfo nodes[hci::kMaxNodes];
uint8_t alive_count = 0;

int birdie_state = -1;
int birdie_triggers = 0;
uint32_t birdie_seen_ms = 0;
int tempo_score = 0;
uint32_t tempo_seen_ms = 0;

uint32_t seq = 0;
uint32_t last_report_ms = 0;
uint32_t last_count_ms = 0;
uint32_t last_reset_ms = 0;
uint32_t last_heartbeat_ms = 0;

char serial_line[48];
size_t serial_len = 0;

NodeInfo* nodeFor(uint8_t id) {
    if (id < 1 || id > hci::kMaxNodes) {
        return nullptr;
    }
    return &nodes[id - 1];
}

void recountAlive() {
    alive_count = 0;
    for (const NodeInfo& node : nodes) {
        if (node.alive) {
            ++alive_count;
        }
    }
}

void onFrame(const uint8_t* mac, const hci::Frame& frame) {
    char mac_text[18];
    hci::Net::macToString(mac, mac_text, sizeof(mac_text));
    const uint32_t now = millis();

    switch (frame.type) {
        case hci::PacketType::AckDiscovery:
        case hci::PacketType::AckCount:
        case hci::PacketType::AckReset: {
            NodeInfo* node = nodeFor(frame.src);
            if (node == nullptr) {
                break;
            }
            node->seen = true;
            node->alive = true;
            node->last_seen_ms = now;
            strncpy(node->mac, mac_text, sizeof(node->mac) - 1);
            if (frame.type == hci::PacketType::AckReset) {
                node->count = 0;
            } else {
                node->count = frame.data1;
            }
            if ((frame.type == hci::PacketType::AckCount ||
                 frame.type == hci::PacketType::AckReset) &&
                frame.data2 > 0 && frame.data2 < 6000) {
                node->battery_mv = frame.data2;
            }
            recountAlive();
            break;
        }
        case hci::PacketType::Heartbeat: {
            NodeInfo* node = nodeFor(frame.src);
            if (node != nullptr) {
                node->seen = true;
                node->alive = true;
                node->last_seen_ms = now;
                node->count = frame.data1;
                if (frame.data2 > 0 && frame.data2 < 6000) {
                    node->battery_mv = frame.data2;
                }
                strncpy(node->mac, mac_text, sizeof(node->mac) - 1);
                recountAlive();
            }
            break;
        }
        case hci::PacketType::BirdieTelemetry:
            birdie_state = frame.data1;
            birdie_triggers = frame.data2;
            birdie_seen_ms = now;
            break;
        case hci::PacketType::TempoTelemetry:
            tempo_score = frame.data1;
            tempo_seen_ms = now;
            break;
        default:
            break;
    }
}

void broadcastCommand(hci::PacketType type) {
    hci::Frame frame;
    frame.type = type;
    frame.src = 0;
    frame.dst = hci::kBroadcastId;
    frame.seq = static_cast<uint16_t>(seq++);
    frame.uptime_s = millis() / 1000;
    frame.epoch = net.epoch();
    net.broadcastFrame(frame);
}

void discoverNodes() {
    for (NodeInfo& node : nodes) {
        node.alive = false;
    }
    for (int attempt = 0; attempt < 3; ++attempt) {
        broadcastCommand(hci::PacketType::Discovery);
        delay(150);
        net.loop();
    }
    recountAlive();
    Serial.printf("Discovery complete: %u node(s) alive\r\n", alive_count);
}

void countNodes() {
    broadcastCommand(hci::PacketType::Count);
    delay(250);
    net.loop();
    Serial.println(F("Counters:"));
    for (uint8_t i = 0; i < hci::kMaxNodes; ++i) {
        if (nodes[i].alive) {
            Serial.printf("  node %u: %ld (battery %d mV)\r\n", i + 1,
                          static_cast<long>(nodes[i].count), nodes[i].battery_mv);
        }
    }
}

void resetNodes() {
    broadcastCommand(hci::PacketType::Reset);
    delay(250);
    net.loop();
    for (NodeInfo& node : nodes) {
        if (node.alive) {
            node.count = 0;
        }
    }
    Serial.println(F("All alive nodes reset"));
}

const char* birdieStateName() {
    switch (birdie_state) {
        case 0:
            return "quiet";
        case 1:
            return "singing";
        case 2:
            return "sleeping";
        default:
            return "unknown";
    }
}

void buildStateJson(char* out, size_t cap) {
    JsonDocument doc;
    doc["device"] = "base";
    doc["site"] = netcfg.site;
    doc["alive"] = alive_count;
    doc["epoch"] = net.epoch();
    doc["uptime"] = millis() / 1000;
    doc["rssi"] = net.rssi();

    JsonArray node_array = doc["nodes"].to<JsonArray>();
    for (uint8_t i = 0; i < hci::kMaxNodes; ++i) {
        if (!nodes[i].seen) {
            continue;
        }
        JsonObject entry = node_array.add<JsonObject>();
        entry["id"] = i + 1;
        entry["alive"] = nodes[i].alive;
        entry["count"] = nodes[i].count;
        entry["battery_mv"] = nodes[i].battery_mv;
        entry["mac"] = nodes[i].mac;
        entry["age_ms"] = millis() - nodes[i].last_seen_ms;
    }

    JsonObject birdie = doc["birdie"].to<JsonObject>();
    birdie["state"] = birdieStateName();
    birdie["triggers"] = birdie_triggers;
    birdie["age_ms"] = birdie_seen_ms == 0 ? -1 : static_cast<long>(millis() - birdie_seen_ms);

    JsonObject tempo = doc["tempo"].to<JsonObject>();
    tempo["score"] = tempo_score;
    tempo["age_ms"] = tempo_seen_ms == 0 ? -1 : static_cast<long>(millis() - tempo_seen_ms);

    serializeJson(doc, out, cap);
}

const char kIndexHtml[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>BirdieNet base station</title>
<style>
:root{color-scheme:dark}
body{margin:0;font:15px/1.5 system-ui,sans-serif;background:#0b1120;color:#e2e8f0}
main{max-width:820px;margin:0 auto;padding:32px 20px}
h1{font-size:22px;margin:0 0 4px}
p.sub{margin:0 0 24px;color:#94a3b8}
.cards{display:flex;gap:12px;flex-wrap:wrap;margin-bottom:24px}
.card{flex:1 1 150px;background:#111a2e;border:1px solid #1e2a44;border-radius:14px;padding:14px}
.card b{display:block;font-size:26px;color:#22d3ee}
.card span{color:#94a3b8;font-size:12px;text-transform:uppercase;letter-spacing:.08em}
table{width:100%;border-collapse:collapse;background:#111a2e;border-radius:14px;overflow:hidden}
th,td{padding:10px 12px;text-align:left;border-bottom:1px solid #1e2a44}
th{font-size:11px;text-transform:uppercase;letter-spacing:.08em;color:#94a3b8}
td.mono{font-family:ui-monospace,monospace}
tr:last-child td{border-bottom:0}
.dot{display:inline-block;width:8px;height:8px;border-radius:50%;margin-right:6px}
.on{background:#34d399}.off{background:#64748b}
button{background:#22d3ee;color:#06202a;border:0;border-radius:9px;padding:9px 14px;font-weight:600;cursor:pointer;margin-right:8px}
button.ghost{background:transparent;color:#e2e8f0;border:1px solid #334155}
#log{color:#94a3b8;font-size:13px;margin-top:12px;min-height:20px}
</style></head><body><main>
<h1>BirdieNet base station</h1>
<p class="sub" id="sub">connecting...</p>
<div class="cards">
<div class="card"><b id="alive">-</b><span>alive nodes</span></div>
<div class="card"><b id="total">-</b><span>people in gallery</span></div>
<div class="card"><b id="birdie">-</b><span>birdie</span></div>
<div class="card"><b id="tempo">-</b><span>tempo score</span></div>
</div>
<table><thead><tr><th>node</th><th>state</th><th>count</th><th>battery</th><th>last seen</th></tr></thead>
<tbody id="rows"><tr><td colspan="5">no data yet</td></tr></tbody></table>
<div style="margin-top:16px">
<button onclick="cmd('discover')">Discover</button>
<button onclick="cmd('count')">Count</button>
<button class="ghost" onclick="cmd('reset')">Reset</button>
</div><div id="log"></div>
<script>
const $=id=>document.getElementById(id);
async function tick(){
  try{
    const s=await (await fetch('/api/state')).json();
    $('sub').textContent=`site ${s.site} - ${s.alive} alive - uptime ${s.uptime}s`;
    $('alive').textContent=s.alive;
    $('total').textContent=(s.nodes||[]).filter(n=>n.alive).reduce((a,n)=>a+n.count,0);
    $('birdie').textContent=s.birdie.state;
    $('tempo').textContent=s.tempo.score;
    const rows=(s.nodes||[]).map(n=>`<tr><td>${n.id}</td>
      <td><span class="dot ${n.alive?'on':'off'}"></span>${n.alive?'alive':'stale'}</td>
      <td class="mono">${n.count}</td><td class="mono">${n.battery_mv} mV</td>
      <td class="mono">${Math.round(n.age_ms/1000)}s</td></tr>`).join('');
    $('rows').innerHTML=rows||'<tr><td colspan="5">no nodes discovered</td></tr>';
  }catch(e){$('sub').textContent='base station offline';}
}
async function cmd(name){
  $('log').textContent=`running ${name}...`;
  const r=await fetch('/api/'+name,{method:'POST'});
  $('log').textContent=`${name}: ${await r.text()}`;
  tick();
}
setInterval(tick,1000);tick();
</script></main></body></html>)HTML";

void printMenu() {
    Serial.println();
    Serial.println(F("People Counter Basestation (BirdieNet 2.x)"));
    Serial.printf("Alive nodes: %u   Site: %s\r\n", alive_count, netcfg.site);
    Serial.println(F("1. Discover Nodes"));
    Serial.println(F("2. Get Current People Count from All Nodes"));
    Serial.println(F("3. Reset All Nodes' Count to Zero"));
    Serial.println(F("4. Status / Copyright"));
}

void handleCommand(char* line) {
    switch (line[0]) {
        case '1':
            discoverNodes();
            break;
        case '2':
            countNodes();
            break;
        case '3':
            resetNodes();
            break;
        case '4':
            Serial.println(F("BirdieNet 2.x - ESP32 rewrite of the 2005 Cornell HCI project."));
            Serial.println(F("Original authors: Arun Israel and Eric Lee (2005)."));
            Serial.println(F("MIT licensed; see LICENSE and NOTICE."));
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

void publishBridge() {
    static char payload[1024];
    buildStateJson(payload, sizeof(payload));
    net.publish("base/state", payload, true);

    JsonDocument doc;
    doc["device"] = "base";
    doc["alive"] = alive_count;
    doc["epoch"] = net.epoch();
    char small[192];
    serializeJson(doc, small, sizeof(small));
    net.publish("base/health", small, true);
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(50);

    store.begin();
    cfg = store.loadDevice();
    netcfg = store.loadNetwork();

    setenv("TZ", HCI_TIMEZONE, 1);
    tzset();

    char hostname[40];
    snprintf(hostname, sizeof(hostname), "base-%s", netcfg.site);
    char client_id[48];
    snprintf(client_id, sizeof(client_id), "base-%s", netcfg.site);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "hci/%s", netcfg.site);

    net.beginWifi(netcfg.ssid, netcfg.password, hostname);
    net.beginMqtt(netcfg.mqtt_host, netcfg.mqtt_port, netcfg.mqtt_user, netcfg.mqtt_password,
                  client_id, prefix);
    net.beginEspNow(onFrame);
    net.beginOta(hostname, netcfg.ota_password);
    net.syncTime(5000);

    server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", kIndexHtml); });
    server.on("/api/state", HTTP_GET, []() {
        static char payload[1024];
        buildStateJson(payload, sizeof(payload));
        server.sendHeader("Access-Control-Allow-Origin", "*");
        server.send(200, "application/json", payload);
    });
    server.on("/api/discover", HTTP_POST, []() {
        discoverNodes();
        server.send(200, "text/plain", "discovery complete");
    });
    server.on("/api/count", HTTP_POST, []() {
        countNodes();
        server.send(200, "text/plain", "count complete");
    });
    server.on("/api/reset", HTTP_POST, []() {
        resetNodes();
        server.send(200, "text/plain", "reset complete");
    });
    server.onNotFound([]() { server.send(404, "text/plain", "not found"); });
    server.begin();

    const uint32_t now = millis();
    last_report_ms = now;
    last_count_ms = now;
    last_reset_ms = now;
    last_heartbeat_ms = now;

    Serial.printf("\r\nBirdieNet base station %s\r\n", HCI_VERSION_STRING);
    printMenu();
    discoverNodes();
}

void loop() {
    net.loop();
    net.handleOta();
    server.handleClient();
    pollSerial();

    const uint32_t now = millis();

    if (now - last_report_ms >= HCI_STATE_REPORT_MS) {
        last_report_ms = now;
        publishBridge();
    }

    if (now - last_count_ms >= 10UL * 60UL * 1000UL) {
        last_count_ms = now;
        countNodes();
    }

    if (now - last_reset_ms >= 24UL * 60UL * 60UL * 1000UL) {
        last_reset_ms = now;
        resetNodes();
    }

    if (now - last_heartbeat_ms >= HCI_HEARTBEAT_MS) {
        last_heartbeat_ms = now;
        hci::Frame frame;
        frame.type = hci::PacketType::Heartbeat;
        frame.src = 0;
        frame.dst = hci::kBroadcastId;
        frame.seq = static_cast<uint16_t>(seq++);
        frame.data1 = alive_count;
        frame.data2 = static_cast<int16_t>(net.rssi());
        frame.uptime_s = millis() / 1000;
        frame.epoch = net.epoch();
        net.broadcastFrame(frame);
    }

    delay(10);
}
