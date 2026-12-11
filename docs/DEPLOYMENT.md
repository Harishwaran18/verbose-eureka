# Deployment guide

This is the checklist for putting BirdieNet into a real gallery. It assumes one
base station, 1-15 counter nodes, one or more birdies, and one tempo indicator.

## 1. Before you start

- **Signage.** Post a notice that anonymous presence is measured. The system
  cannot identify anyone, but visitors still deserve to know.
- **Retention.** Decide how long presence logs are kept and who can read them.
  Delete them at the end of the research window.
- **Power.** Confirm a mains outlet at the base station and at every birdie.
  Counter nodes can run on battery for a day, not a month.
- **Wi-Fi survey.** The base station needs at least -75 dBm at its location.
  Nodes do not need Wi-Fi if they use ESP-NOW only.
- **ESP-NOW range.** Walk the gallery with a node and watch `rssi` in the serial
  console. Plan for 30-70 m indoors through one or two walls.

## 2. Network plan

| Item | Recommendation |
|---|---|
| Wi-Fi band | 2.4 GHz only (ESP32 has no 5 GHz) |
| Security | WPA2/WPA3-Personal or enterprise |
| VLAN | Dedicated museum-IoT VLAN, no inbound internet |
| MQTT broker | Mosquitto, EMQX, or the museum's existing broker |
| MQTT transport | TLS on 8883 for production (`HCI_MQTT_TLS=1`) |
| MQTT ACL | Each device may publish only under `hci/<site>/...` |
| DHCP | Reserve leases for the base station and any MQTT-direct device |
| NTP | Allow UDP 123 outbound, or run a local NTP server |

Suggested broker ACL:

```text
user birdie-* 
topic write hci/cornell-museum/#
topic read  hci/cornell-museum/+/+/command
```

## 3. Provisioning

### Option A: compile-time secrets (simplest)

```bash
cp firmware/include/secrets.h.example firmware/include/secrets.h
$EDITOR firmware/include/secrets.h
```

Set the Wi-Fi SSID/password, MQTT host/port/credentials, site id, and OTA
password. `secrets.h` is git-ignored.

### Option B: NVS overrides (no rebuild)

`ConfigStore` reads `hci-net` and `hci-dev` namespaces first and falls back to
the compile-time defaults. You can write them from a provisioning sketch or add
a serial command. The keys are:

| Namespace | Key | Type |
|---|---|---|
| `hci-net` | `ssid`, `wifi_pass` | string |
| `hci-net` | `mqtt_host`, `mqtt_port` | string, u16 |
| `hci-net` | `mqtt_user`, `mqtt_pass` | string |
| `hci-net` | `site`, `ota_pass` | string |
| `hci-dev` | `node_id` | u8 |
| `hci-dev` | `tof_mm` | u16 |
| `hci-dev` | `volume`, `quiet_ms`, `sing_ms`, `sleep_ms` | u8/u32 |
| `hci-dev` | `rec_start`, `rec_end` | u8 |

### Node IDs

- Counter nodes: 1-15. Each must be unique.
- Tempo indicator: 101.
- Base station: 0.
- Birdies: 1-15 as well, but they only send telemetry; avoid collisions with
  counter nodes on the same ESP-NOW channel if you care about the dashboard.

Set the id at build time with `-D HCI_NODE_ID=n`, or at runtime with the serial
command `4 <id>` on a counter node.

## 4. Flash and commission

```bash
pip install platformio
cd firmware

# build everything first
pio run

# counter node 1
pio run -e counter_node -t upload
pio device monitor -b 115200
# in the monitor: 1 (show count), 3 (recalibrate), 4 1 (set id)

# birdie
pio run -e birdie -t upload

# tempo
pio run -e tempo -t upload

# base station
pio run -e base_station -t upload
```

Commissioning checks:

- [ ] Serial banner shows the expected firmware version and node id.
- [ ] `rssi` is better than -75 dBm at the final mounting position.
- [ ] Base station `1` (discover) reports every node alive.
- [ ] Base station `2` (count) returns plausible numbers.
- [ ] Walking through a node increments and decrements the count.
- [ ] The birdie sings after the quiet period and stops on motion.
- [ ] The tempo line appears in the serial console and on MQTT.
- [ ] The base station page at `http://<base-ip>/` shows the node table.
- [ ] `mosquitto_sub -t 'hci/<site>/#' -v` shows retained state.

## 5. OTA updates

ArduinoOTA is enabled by default (`HCI_ENABLE_OTA=1`). The hostname is
`<role>-<site>[-<id>]`, for example `node-cornell-museum-3`.

```bash
# from firmware/
pio run -e counter_node -t upload --upload-port node-cornell-museum-3.local
```

Or use the Arduino IDE's network port, or `espota.py`:

```bash
python ~/.platformio/packages/framework-arduinoespressif32/tools/espota.py \
  -i 192.168.1.53 -p 3232 -a "$HCI_OTA_PASSWORD" -f .pio/build/counter_node/firmware.bin
```

For production, sign images and enable Secure Boot v2 + Flash Encryption. Do not
leave the OTA password at the default.

## 6. Monitoring

Minimum viable monitoring:

```bash
# all retained state
mosquitto_sub -h broker -t 'hci/+/#' -v

# only node counts
mosquitto_sub -h broker -t 'hci/+/nodes/+/state' -v

# base station health
mosquitto_sub -h broker -t 'hci/+/base/health' -v
```

Alerts worth adding:

- No `base/health` for 5 minutes.
- A node marked `alive: false` for two consecutive discoveries.
- Battery below 3.4 V.
- Birdie `audio: false` (SD card missing or DFPlayer fault).
- Tempo `age_ms` older than 60 s.

## 7. Maintenance

| Interval | Task |
|---|---|
| Weekly | Check the dashboard, battery voltages, and event log volume |
| Monthly | Export and archive the birdie trigger log (`1` on serial) |
| Monthly | Clean PIR domes and ToF windows |
| Quarterly | Update firmware over OTA, rotate MQTT credentials |
| Yearly | Replace batteries, inspect cabling and mounts |

Exporting the birdie log:

```bash
python tools/hci_cli.py --port /dev/ttyUSB0 dump > birdie-day.txt
```

## 8. Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Node never discovered | Different ESP-NOW channel | Join the same AP or set a fixed channel |
| Node discovered but count stuck | ToF threshold wrong | Lower/raise `HCI_TOF_THRESHOLD_MM`; watch `rawA/rawB` |
| Count drifts in one direction | Sensors mounted side by side instead of along travel | Rotate the pair 90° |
| Birdie never sings | Constant motion in the zone | Use `Force song` to test; lower `HCI_BIRDIE_QUIET_MS` for a demo |
| Birdie sings at night | Sleep timer too long | Lower `HCI_BIRDIE_SLEEP_MS` |
| False birdie triggers | DFPlayer current spike on the 5 V rail | Separate supply, 1000 µF bulk capacitor |
| Tempo always zero | Baseline outside the bins | Recalibrate with `c`; check the PIR supply |
| MQTT reconnects constantly | Weak Wi-Fi or duplicate client id | Check RSSI; client id includes the node id |
| Base page unreachable | Base station not on Wi-Fi | Check serial `rssi`; DHCP lease |
| OTA fails | Wrong password or hostname | Check `HCI_OTA_PASSWORD`; use the IP |

## 9. Scaling

- **Nodes.** `HCI_MAX_NODES` is 15. ESP-NOW handles far more, but the base
  station's serial menu and node table are sized for the original requirement.
- **Traffic.** Each node publishes state every 10 s and a heartbeat every 60 s.
  Fifteen nodes is under 3 messages per second, trivial for any broker.
- **Channels.** All devices on one channel is simplest. For more than ~30
  devices, use multiple base stations on different channels and merge in MQTT.
- **Retention.** The birdie log holds three days. If you need longer, export
  monthly or add an SD card and a CSV writer.

## 10. Privacy and ethics

BirdieNet measures presence with PIR, time-of-flight, and light. It has no
camera, microphone, or Wi-Fi/BLE MAC collection. Do not add any.

- Post signage at each entrance.
- Publish only aggregate counts, never per-visitor traces.
- Keep raw presence logs on the museum's network, not on the public internet.
- Delete logs after the research window.
- Tell the ethics board or IRB what is measured and for how long.
