# Changelog

All notable changes to this project are documented here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [2.0.0] - 2026-12-11

First public release of BirdieNet, a real-time presence monitoring system for
museums and galleries.

### Added

- `birdie` firmware: PIR-triggered MP3 bird song, quiet / sing / sleep state
  machine, deep-sleep wake on PIR, and a flash-backed 30-second trigger log.
- `tempo` firmware: auto-calibrated PIR envelope classifier with six speed
  bands and a 0-100 movement score.
- `counter_node` firmware: bidirectional people counter with time-of-flight and
  photodiode sensor backends, directional state machine, and NVS-persisted
  counts.
- `base_station` firmware: ESP-NOW collector, MQTT bridge, HTTP JSON API, SSE
  dashboard, SNTP clock, discovery / count / reset commands, and per-node
  health.
- Shared `hci_core` library: versioned ESP-NOW frame with CRC-16/CCITT, JSON
  schemas, Wi-Fi/MQTT helpers with backoff, NVS settings, and the bucketed
  trigger log.
- Live simulator and real-time dashboard (`make demo`) with SSE streaming,
  interactive controls, and an on-air frame inspector.
- `tools/hci_frame.py` reference codec and `tools/hci_cli.py` serial CLI.
- Documentation: architecture, protocol, hardware/BOM, deployment.
- Open-source project files: MIT license, Contributor Covenant 2.1,
  contributing guide, security policy, issue/PR templates, CI workflows.
