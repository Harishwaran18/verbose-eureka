# Changelog

All notable changes to this project are documented here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [2.0.0] - 2026-12-11

The ESP32 rewrite. Functionally equivalent to the 2005 Mega32 installation,
with a modern transport, power model, and observability stack.

### Added

- `birdie` firmware: PIR attractor with DFPlayer Mini MP3 playback, the
  original 120 s / 600 s state machine, deep-sleep wake on PIR, and a
  flash-backed 30-second trigger log that is byte-compatible with the 2005
  packed 4-bit format.
- `tempo` firmware: auto-calibrated PIR envelope classifier with six legacy
  speed bins plus a slope-based speed score (the "future improvement" from the
  2005 report).
- `counter_node` firmware: bidirectional people counter with two sensor
  backends (LED-as-light-sensor and VL53L1X time-of-flight), the original
  NO_MOTION / POSSIBLE / FORWARDS / BACKWARDS state machine, and NVS-persisted
  counts.
- `base_station` firmware: ESP-NOW collector, MQTT bridge, HTTP JSON API,
  SNTP clock, discovery / count / reset commands, and per-node health.
- Shared `hci_core` library: versioned ESP-NOW frame with CRC-16/CCITT,
  JSON schemas, Wi-Fi/MQTT helpers with backoff, NVS settings, and the
  bucketed trigger log.
- Live simulator and real-time dashboard (`make demo`) with SSE streaming,
  interactive controls, and a legacy-vs-modern packet inspector.
- `tools/hci_frame.py` reference codec and `tools/hci_cli.py` serial CLI.
- Documentation: architecture, protocol, hardware/BOM, migration guide,
  deployment guide.
- Open-source project files: MIT license, Contributor Covenant 2.1,
  contributing guide, security policy, issue/PR templates, CI workflows.

### Changed

- Radio: 433 MHz Radiotronix AM link + Manchester encoding + odd parity
  replaced by ESP-NOW (Wi-Fi) with CRC-16 and sequence numbers, bridged to MQTT.
- Node identity: hard-coded `THIS_NODE_NUM` replaced by NVS-provisioned ID.
- Audio: Winbond ISD2560P analog voice chip replaced by DFPlayer Mini MP3.
- Time: free-running counters replaced by SNTP.
- Data export: HyperTerminal hex dump replaced by JSON/CSV over MQTT and HTTP.

### Preserved

- The attractor's 2-minute quiet / 10-minute sing / sleep behaviour.
- The tempo indicator's six-region reporting format.
- The people counter's directional state machine and 300 ms crossing window.
- The base station's discovery, count, and reset workflow.
- The 30-second, 4-bit saturated trigger bucket format (for old datasets).

### Deprecated

- The 4-byte parity packet is superseded by the v2 frame. The 2005 sources and
  their packet format are described in `legacy/README.md` and Appendix E of the
  design report.

## [1.0.0] - 2005-05-06

Original Cornell MEng project by Arun Israel and Eric Chieh-Yin Lee. See
`HCI_ResearchReport_Final.pdf` and `legacy/`.
