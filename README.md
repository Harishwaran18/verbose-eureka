# BirdieNet

**ESP32 rewrite of the Cornell HCI "Wireless People Counting Sensor Network, People Attractor, and Tempo Indicator" (2005).**

[![License: MIT](https://img.shields.io/badge/License-MIT-22d3ee.svg)](LICENSE)
[![Firmware: ESP32](https://img.shields.io/badge/firmware-ESP32-e7352c.svg)](firmware)
[![Framework: Arduino](https://img.shields.io/badge/framework-Arduino-00979d.svg)](https://www.arduino.cc/)
[![Transport: ESP--NOW + MQTT](https://img.shields.io/badge/transport-ESP--NOW%20%2B%20MQTT-8b5cf6.svg)](docs/PROTOCOL.md)
[![Code of Conduct](https://img.shields.io/badge/contributor%20covenant-2.1-4baaaa.svg)](CODE_OF_CONDUCT.md)

BirdieNet keeps the behaviour of the original museum installation and replaces
the 2005 hardware and software stack with modern, open, network-native parts:
ESP32 modules, time-of-flight and PIR sensing, ESP-NOW, MQTT, HTTP, OTA, and a
live dashboard. The system measures **presence, not people** - no cameras, no
identity, no MAC tracking.

> **Live prototype:** run `make demo` and open <http://localhost:12000>.
> In this environment the demo is served on port 12000
> (<https://work-1-hoydkusbzwkbocxl.prod-runtime.all-hands.dev/>).

---

## What is in the box

The original project had three devices. BirdieNet keeps all three and adds the
base station that ties them together.

| Device | 2005 | BirdieNet (2026) |
|---|---|---|
| **Birdie** (people attractor) | ATmega32 + PIR + Winbond ISD2560P analog voice chip | ESP32 + PIR + DFPlayer Mini MP3, deep sleep, flash trigger log |
| **Tempo indicator** | ATmega32 + PIR + RS-232 | ESP32 + PIR envelope classifier + slope speed score, MQTT/HTTP |
| **People counter node** | ATmega32 + LEDs-as-light-sensors + 433 MHz AM + Manchester | ESP32 + two VL53L1X ToF (or LED photodiode) + ESP-NOW |
| **Base station** | ATmega32 + 433 MHz receiver + HyperTerminal | ESP32 + ESP-NOW + MQTT + HTTP JSON API + SNTP |
| **Client** | HyperTerminal / Java + Macromedia Director | Live web dashboard, MQTT consumers, CSV/JSON export |

### Feature parity and upgrades

- 2-minute quiet / 10-minute sing / sleep attractor state machine: **preserved**
- 30-second, 4-bit saturated trigger buckets, 10:00-17:00, 3 days: **preserved
  and byte-compatible** with the 2005 log format
- Six-region tempo report (`slowH midH fastH fastL midL slowL`): **preserved**
- Directional counter state machine and 300 ms crossing window: **preserved**
- Discovery / count / reset workflow: **preserved**
- RF link: **upgraded** from 433 MHz AM + Manchester + odd parity to ESP-NOW
  with CRC-16 and sequence numbers
- Clock: **upgraded** from free-running counters to SNTP + drift-corrected
  fallback
- Identity: **upgraded** from hard-coded `THIS_NODE_NUM` to NVS provisioning
- Observability: **upgraded** from a serial hex dump to MQTT topics, HTTP JSON,
  and a real-time dashboard
- Power: **upgraded** from always-on to light sleep + PIR deep-sleep wake
- Security: **upgraded** from no auth to NVS secrets, TLS MQTT (pin a CA),
  password-protected OTA, and Secure Boot / Flash Encryption guidance

---

## Architecture

```text
                        museum gallery / zone
  +-----------+        +----------------+        +----------------+
  |  Birdie   |        |  Counter node  |        |  Counter node  |
  | PIR + MP3 |        | ToF / LED pair |        | ToF / LED pair |
  +-----+-----+        +-------+--------+        +-------+--------+
        |                      |                         |
        | ESP-NOW / MQTT       | ESP-NOW                 | ESP-NOW
        v                      v                         v
  +-------------------------------------------------------------+
  |                       Base station                          |
  |  ESP-NOW collector -> ring buffers -> MQTT bridge -> HTTP   |
  +----------------------------+--------------------------------+
                               |  MQTT (TLS)
                               v
  +-------------------------------------------------------------+
  |  Dashboard / researcher tools / museum media controller     |
  +-------------------------------------------------------------+

  Tempo indicator --- ESP-NOW or MQTT ---> Base station ---> dashboard
```

Full diagrams and state machines: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

---

## Quick start

### 1. Live prototype (no hardware)

```bash
make demo
# open http://localhost:12000
```

The simulator runs the real state machines and protocol, streams state over
Server-Sent Events, and lets you inject visitors, toggle the birdie, and inspect
the on-air frame next to the 2005 4-byte packet.

### 2. Firmware

```bash
pip install platformio
cd firmware
cp include/secrets.h.example include/secrets.h   # fill in Wi-Fi + MQTT
pio run                       # build all targets
pio run -e counter_node -t upload
pio device monitor -b 115200
```

| Target | Board | Key parts |
|---|---|---|
| `birdie` | `esp32dev` | PIR (GPIO 27), DFPlayer Mini (UART2), BUSY (GPIO 26) |
| `tempo` | `esp32dev` | PIR analog envelope (GPIO 34) |
| `counter_node` | `esp32dev` | 2x VL53L1X on I2C, or 2x LED photodiodes on ADC1 |
| `base_station` | `esp32dev` | ESP-NOW + Wi-Fi + MQTT + HTTP |

Pin maps, wiring, and the bill of materials: [docs/HARDWARE.md](docs/HARDWARE.md).

### 3. Reference tooling

```bash
python tools/hci_cli.py --port /dev/ttyUSB0 menu     # serial menu
python tools/hci_cli.py --port /dev/ttyUSB0 dump     # trigger log as printed by the device
python tools/hci_frame.py --demo                     # encode/decode a frame
```

---

## Repository layout

```text
.
├── firmware/
│   ├── platformio.ini              # four ESP32 targets
│   ├── lib/hci_core/               # shared protocol, net, log, sensor code
│   └── src/{birdie,tempo,counter_node,base_station}/
├── simulator/                      # live, hardware-free prototype + dashboard
├── tools/                          # frame codec, serial CLI
├── tests/                          # Python unit tests
├── docs/                           # architecture, protocol, hardware, migration
├── legacy/                         # provenance and attribution for the 2005 project
└── HCI_ResearchReport_Final.pdf    # original design report
```

---

## Documentation

- [Architecture and state machines](docs/ARCHITECTURE.md)
- [Protocol: ESP-NOW frame, MQTT topics, JSON schemas](docs/PROTOCOL.md)
- [Hardware: pin maps, wiring, BOM, calibration](docs/HARDWARE.md)
- [Migration guide: Mega32 to ESP32](docs/MIGRATION.md)
- [Deployment guide: museum install, power, OTA, privacy](docs/DEPLOYMENT.md)
- [Legacy sources and attribution](legacy/README.md)

---

## Design notes

**Why ESP-NOW and MQTT?** ESP-NOW gives the low-latency, connectionless
node-to-base link that the 433 MHz AM link provided, without a router in the
loop. MQTT then makes the data available to any number of consumers (dashboard,
research notebooks, the museum's media controller) and is the natural place for
TLS and authentication.

**Why keep the old log format?** The 2005 trigger log packs two 30-second
counts into one byte, each saturated at 15. Keeping that layout means archived
datasets and new datasets can be analysed with the same scripts. The ESP32 has
orders of magnitude more flash, so the log is also exported as JSON and CSV.

**Why auto-calibrate the tempo baseline?** The original firmware compared the
PIR against a fixed nominal ADC value, which drifted with temperature and
supply voltage. BirdieNet tracks a slow EWMA baseline, applies a deadband, and
additionally reports the peak slope as a speed score - the improvement the 2005
report itself proposed.

**Why time-of-flight?** The original LED photodiode pair could not distinguish
two people crossing in opposite directions and was sensitive to clothing and
background colour. Two ToF sensors give a clean, direction-aware trigger. The
LED backend is retained as a compile-time option for legacy hardware.

---

## Contributing

Contributions are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) and the
[Code of Conduct](CODE_OF_CONDUCT.md). Security issues go through
[SECURITY.md](SECURITY.md), not the public issue tracker.

## License

New code and documentation: [MIT](LICENSE).
The 2005 design and sources are the work of Arun Israel and Eric Chieh-Yin Lee.
They are reproduced in Appendix E of the design report and are not relicensed
here; see [NOTICE](NOTICE) and [legacy/README.md](legacy/README.md).

## Credits

- Original design and implementation: **Arun Israel** and **Eric Chieh-Yin Lee**,
  Cornell University, 2005. Advisor: **Dr. Bruce R. Land**. Client: **Kirsten
  Boehner**, Cornell HCI Group.
- ESP32 rewrite, tooling, and documentation: BirdieNet contributors.
