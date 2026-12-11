# Protocol

BirdieNet replaces the 2005 4-byte, 7-bit, odd-parity packet with a 22-byte
versioned frame carrying a CRC-16 and a real clock. The frame is used on
ESP-NOW and is mirrored as JSON over MQTT.

## Frame format

All multi-byte fields are **little endian**.

| Offset | Size | Field | Description |
|---:|---:|---|---|
| 0 | 2 | `magic` | `0x4843` (`'H' 'C'`) |
| 2 | 1 | `version` | `2` |
| 3 | 1 | `type` | packet type, see below |
| 4 | 1 | `src` | sender id: 1-15 node, 101 tempo, 0 base station |
| 5 | 1 | `dst` | `0xFF` broadcast, `0` base station, otherwise node id |
| 6 | 2 | `seq` | per-sender sequence number, wraps at 65535 |
| 8 | 2 | `data1` | signed 16-bit payload (count, state, score) |
| 10 | 2 | `data2` | signed 16-bit payload (battery mV, flags, RSSI) |
| 12 | 4 | `uptime_s` | seconds since boot |
| 16 | 4 | `epoch` | Unix time, `0` if SNTP has not synced |
| 20 | 2 | `crc` | CRC-16/CCITT-FALSE over bytes 0..19 |

Total: **22 bytes**, well under the 250-byte ESP-NOW payload limit.

### CRC-16/CCITT-FALSE

| Parameter | Value |
|---|---|
| Polynomial | `0x1021` |
| Initial value | `0xFFFF` |
| Input reflection | no |
| Output reflection | no |
| Final XOR | `0x0000` |
| Check (`"123456789"`) | `0x29B1` |

A frame with a bad CRC, wrong magic, wrong version, or the wrong length is
dropped without touching device state.

## Packet types

| Value | Name | Direction | `data1` | `data2` |
|---:|---|---|---|---|
| 1 | `Discovery` | base -> all | 0 | 0 |
| 2 | `Count` | base -> all | 0 | 0 |
| 3 | `Reset` | base -> all | 0 | 0 |
| 4 | `AckDiscovery` | node -> base | current count | `1` if sensor healthy |
| 5 | `AckCount` | node -> base | current count | battery mV |
| 6 | `AckReset` | node -> base | 0 | battery mV |
| 7 | `BirdieTelemetry` | birdie -> all | state (0 quiet, 1 singing, 2 sleeping) | triggers since last report |
| 8 | `TempoTelemetry` | tempo -> all | speed score 0-100 | fast crossings in window |
| 9 | `Heartbeat` | any -> all | device-specific | battery mV or RSSI |

`dst = 0xFF` is broadcast. Replies are unicast to the MAC address of the sender,
not to a logical id, so no node needs to know the base station's id.

### Field semantics by device

| Device | `Heartbeat.data1` | `Heartbeat.data2` |
|---|---|---|
| Birdie | state | RSSI |
| Tempo | speed score | RSSI |
| Counter node | count | battery mV |
| Base station | alive node count | RSSI |

## ESP-NOW behaviour

- **Channel.** ESP-NOW uses the Wi-Fi channel of the access point the base
  station is associated with. If you run without an AP, set the same fixed
  channel on every device (`esp_wifi_set_channel`) and pass it to
  `Net::beginEspNow(handler, channel)`.
- **Peers.** The broadcast peer is added at init. Unicast peers are added on
  first use, up to eight per device.
- **Retries.** The base station sends each command three times, 150 ms apart,
  which matches `NUM_DISC_RETRY = 3` from the 2005 base station. Nodes reply
  once and do not retry; the next command is the retry.
- **Power saving.** `WiFi.setSleep(false)` is required for reliable ESP-NOW
  receive. The birdie still uses ESP32 deep sleep, waking on the PIR pin.

## MQTT

The base station is the MQTT bridge. Devices with Wi-Fi also publish directly.
Topics are namespaced by site and device:

```text
hci/<site>/birdie/<id>/state      retained   full birdie state
hci/<site>/birdie/<id>/event      event      boot, sing_start, sing_stop, wake, sleep
hci/<site>/birdie/<id>/buckets    event      one 30 s bucket
hci/<site>/tempo/<id>/state       retained   six bins + speed score
hci/<site>/nodes/<id>/state       retained   count, sensor state, battery
hci/<site>/nodes/<id>/event       event      one directional crossing
hci/<site>/base/state             retained   node table snapshot
hci/<site>/base/health            retained   alive count + clock
```

`PubSubClient` publishes at QoS 0. If you need QoS 1 or 2, point the devices at
a broker that upgrades, or add a second client library.

### Payloads

`hci/<site>/nodes/<id>/state`

```json
{
  "device": "node",
  "id": 3,
  "count": 42,
  "state": "no_motion",
  "a": false,
  "b": false,
  "rawA": 1340,
  "rawB": 1288,
  "healthy": true,
  "battery_mv": 3980,
  "rssi": -57,
  "epoch": 1765432101,
  "uptime": 8123,
  "fw": "2.0.0"
}
```

`hci/<site>/nodes/<id>/event`

```json
{"device":"node","id":3,"event":"cross","direction":"in","count":43,"epoch":1765432105}
```

`hci/<site>/tempo/<id>/state`

```json
{
  "device": "tempo",
  "id": 101,
  "slowH": 2, "midH": 9, "fastH": 14,
  "fastL": 11, "midL": 6, "slowL": 1,
  "speed_score": 63,
  "band": "medium",
  "peak_slope": 76,
  "baseline": 87,
  "epoch": 1765432100,
  "rssi": -61,
  "fw": "2.0.0"
}
```

`hci/<site>/birdie/<id>/state`

```json
{
  "device": "birdie",
  "id": 1,
  "state": "singing",
  "motion": false,
  "triggers": 4,
  "buckets": 812,
  "audio": true,
  "recording": true,
  "epoch": 1765432100,
  "uptime": 98211,
  "rssi": -64,
  "fw": "2.0.0"
}
```

`hci/<site>/base/state`

```json
{
  "device": "base",
  "site": "cornell-museum",
  "alive": 3,
  "epoch": 1765432100,
  "uptime": 3600,
  "rssi": -52,
  "nodes": [
    {"id": 1, "alive": true, "count": 12, "battery_mv": 4020,
     "mac": "24:6F:28:AA:BB:CC", "age_ms": 2100},
    {"id": 2, "alive": true, "count": 8, "battery_mv": 3980,
     "mac": "24:6F:28:AA:BB:CD", "age_ms": 4200}
  ],
  "birdie": {"state": "quiet", "triggers": 0, "age_ms": 900},
  "tempo": {"score": 41, "age_ms": 1200}
}
```

## Worked examples

`Count` broadcast from the base station, `seq=7`, uptime 1234 s,
epoch 1765432100:

```text
43 48 02 02 00 ff 07 00 00 00 00 00 d2 04 00 00 24 5b 3a 69 48 2b
|magic|v |t |s |d |seq |data1 |data2 |uptime  |epoch   |crc   |
```

`AckCount` from node 3 with 42 people, 3980 mV battery, `seq=8`,
uptime 1235 s, epoch 1765432101:

```text
43 48 02 05 03 00 08 00 2a 00 8c 0f d3 04 00 00 25 5b 3a 69 0a 01
```

Decode them with the reference tool:

```bash
python tools/hci_frame.py --hex "43 48 02 05 03 00 08 00 2a 00 8c 0f d3 04 00 00 25 5b 3a 69 0a 01"
```

## Mapping from the 2005 packet

| 2005 | BirdieNet |
|---|---|
| 4 bytes | 22 bytes |
| 7-bit fields + odd parity | full 16-bit fields + CRC-16 |
| 6 packet types | 9 packet types (telemetry and heartbeat added) |
| No sequence number | 16-bit sequence |
| No clock | `epoch` from SNTP |
| Manchester encoding + sync preamble | ESP-NOW framing |
| Broadcast only | Broadcast commands, unicast replies |
| `TOTAL_NODES = 5` hard-coded | `HCI_MAX_NODES = 15` configurable |
| 14-bit signed count split across 2 bytes | `int16` count in `data1` |

The 14-bit split in the original (`data1 << 7 | data2`) is gone; the full count
now fits in one 16-bit field. The range is still [-32768, 32767], which is more
than the original [-8192, 8191].

## Versioning policy

- `magic` and `version` are checked before anything else.
- New fields are added by bumping `version` and updating `tools/hci_frame.py`.
- Unknown packet types are ignored, never fatal.
- MQTT payloads are additive: consumers must ignore fields they do not know.
