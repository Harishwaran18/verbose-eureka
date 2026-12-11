# BirdieNet

**Real-time presence monitoring for museums and galleries.**

[![License: MIT](https://img.shields.io/badge/License-MIT-22d3ee.svg)](LICENSE)
[![Firmware: ESP32](https://img.shields.io/badge/firmware-ESP32-e7352c.svg)](firmware)
[![Framework: Arduino](https://img.shields.io/badge/framework-Arduino-00979d.svg)](https://www.arduino.cc/)
[![Transport: ESP--NOW + MQTT](https://img.shields.io/badge/transport-ESP--NOW%20%2B%20MQTT-8b5cf6.svg)](docs/PROTOCOL.md)
[![Live: SSE dashboard](https://img.shields.io/badge/live-SSE%20dashboard-34d399.svg)](simulator)
[![Code of Conduct](https://img.shields.io/badge/contributor%20covenant-2.1-4baaaa.svg)](CODE_OF_CONDUCT.md)

BirdieNet is a purpose-built ESP32 system that measures how visitors move
through a space and shows it live. It combines a people attractor, a movement
tempo indicator, a directional people counter, and a base station into one
open, networked installation. The dashboard updates continuously over
Server-Sent Events, and the same data is available over MQTT and a JSON HTTP
API.

The system measures **presence, not identity**: PIR, time-of-flight and
photodiode sensors only. No cameras, no audio recording, no MAC tracking.

> **Live prototype:** run `make demo` and open <http://localhost:12000>.
> In this environment the demo is served on port 12000
> (<https://work-1-hoydkusbzwkbocxl.prod-runtime.all-hands.dev/>).

---

## What it does

| Capability | How it works |
|---|---|
| **Real-time occupancy** | Two time-of-flight sensors per counter node detect direction; the base station aggregates the node table continuously |
| **Flow rate** | Crossings per minute, derived from node events |
| **Movement tempo** | PIR envelope classified into six speed bands plus a 0-100 score |
| **People attractor** | PIR-triggered bird song with quiet / sing / sleep states |
| **Live monitoring** | SSE dashboard, MQTT topics, HTTP JSON, event log |
| **History** | 30-second buckets in LittleFS, CSV/JSON export |
| **Health** | Battery, RSSI, uptime, last-seen and sensor health per node |

## Architecture

```mermaid
flowchart LR
    subgraph Gallery
        B[Birdie<br/>PIR + MP3]
        T[Tempo<br/>PIR envelope]
        N1[Counter node 1<br/>2x ToF]
        N2[Counter node 2<br/>2x ToF]
        N3[Counter node n<br/>2x ToF]
    end

    B -- ESP-NOW telemetry --> BS[Base station<br/>ESP32]
    T -- ESP-NOW telemetry --> BS
    N1 -- ESP-NOW ACK --> BS
    N2 -- ESP-NOW ACK --> BS
    N3 -- ESP-NOW ACK --> BS

    BS -- MQTT / TLS --> BR[(MQTT broker)]
    BS -- HTTP + SSE --> UI[Live dashboard]
    BR --> DASH[Dashboards / notebooks]
    BR --> MEDIA[Media controller]

    B -. optional MQTT .-> BR
    T -. optional MQTT .-> BR
    N1 -. optional MQTT .-> BR
```

- **ESP-NOW** is the low-latency, connectionless node-to-base link.
- **MQTT** carries JSON to dashboards, notebooks and media controllers, and is
  where TLS and authentication live.
- **HTTP + SSE** serves the live dashboard and the JSON API.
- **SNTP** gives every event an absolute timestamp.

## Devices

| Device | Role | Hardware |
|---|---|---|
| **Birdie** | People attractor | ESP32 + PIR + DFPlayer Mini MP3 |
| **Tempo** | Movement speed | ESP32 + PIR + 12-bit ADC |
| **Counter node** | Directional counting | ESP32 + 2x VL53L1X ToF (or 2x photodiode) |
| **Base station** | Aggregation and dashboard | ESP32 + Wi-Fi + MQTT + HTTP |

## Real-time monitoring

The dashboard is the fastest way to see the system working:

- Occupancy and flow charts update from the node table.
- Birdie state, trigger count, bucket count and song time update live.
- Tempo shows the six speed bands and a 0-100 score.
- Each gallery card shows occupancy, in/out totals and sensor state.
- The on-air panel decodes the current ESP-NOW frame.
- The event log records node, birdie, tempo and command events.

Data access:

| Interface | Endpoint / topic |
|---|---|
| Live stream | `GET /events` (SSE) |
| Snapshot | `GET /api/state` |
| Control | `POST /api/discover`, `/api/count`, `/api/reset` |
| MQTT node state | `hci/<site>/nodes/<id>/state` |
| MQTT node events | `hci/<site>/nodes/<id>/event` |
| MQTT birdie | `hci/<site>/birdie/<id>/state` |
| MQTT tempo | `hci/<site>/tempo/<id>/state` |
| MQTT base | `hci/<site>/base/state`, `hci/<site>/base/health` |

## Repository layout

```text
.
├── firmware/
│   ├── platformio.ini              # four ESP32 targets
│   ├── lib/hci_core/               # frame codec, net, log, settings, sensors
│   └── src/{birdie,tempo,counter_node,base_station}/
├── simulator/                      # live, hardware-free prototype + dashboard
├── tools/                          # frame codec, serial CLI
├── tests/                          # Python unit tests
└── docs/                           # architecture, protocol, hardware, deployment
```

## Quick start

### Live simulator (no hardware)

```bash
make demo
# or
python3 simulator/server.py --port 12000
```

Open <http://localhost:12000>. The simulator runs the same state machines as the
firmware: visitor arrivals, directional crossings, birdie singing, tempo
classification, node health and the on-air frame.

### Firmware

```bash
cd firmware
cp include/secrets.h.example include/secrets.h   # Wi-Fi + MQTT
pio run                                          # build all four targets
pio run -e birdie -t upload                      # flash one target
pio device monitor -b 115200
```

## Documentation

- [Architecture and state machines](docs/ARCHITECTURE.md)
- [Protocol: ESP-NOW frame, MQTT topics, JSON schemas](docs/PROTOCOL.md)
- [Hardware: pin maps, wiring, BOM, calibration](docs/HARDWARE.md)
- [Deployment: gallery install, power, OTA, privacy](docs/DEPLOYMENT.md)

## Design principles

**Presence, not identity.** PIR, ToF and photodiode sensors measure occupancy
and motion. There is no camera, no microphone and no MAC collection anywhere in
the data model.

**Real-time first.** The base station keeps the node table live, publishes
retained state, and streams the dashboard over SSE. A new subscriber gets the
current state immediately.

**Open and reproducible.** The frame format, JSON schemas, simulator and tests
are in the repository. The simulator runs with the Python standard library and
no hardware.

**Resilient by default.** ESP-NOW keeps working when Wi-Fi is down. Counts and
trigger buckets survive power loss. Corrupt frames are rejected by CRC-16.

## Contributing

Contributions are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) and the
[Code of Conduct](CODE_OF_CONDUCT.md). Security issues go through
[SECURITY.md](SECURITY.md), not the public issue tracker.

## License

[MIT](LICENSE). Designed and built by **Harishwaran**.
