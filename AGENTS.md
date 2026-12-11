# AGENTS.md

Repository knowledge for AI agents and new contributors.

## What this repo is

BirdieNet is an ESP32 rewrite of a 2005 Cornell HCI museum installation:
a people-attractor birdie, a tempo (movement speed) indicator, a directional
people counter, and a base station. Firmware is C++17 / Arduino / PlatformIO.
The simulator and tools are Python 3 standard library.

## Commands

```bash
make demo                     # live simulator on http://localhost:12000
make test                     # python3 -m unittest discover -s tests -v
make firmware                 # cd firmware && pio run
make lint                     # clang-format + ruff if installed

cd firmware && pio run -e tempo          # build one target
cd firmware && pio run -t upload         # flash
cd firmware && pio device monitor -b 115200
```

`pio` lives in `~/.local/bin` in this container. Export it before use:

```bash
export PATH=$HOME/.local/bin:$PATH
```

## Layout

| Path | What |
|---|---|
| `firmware/lib/hci_core/` | shared frame codec, net, log, settings, sensors |
| `firmware/src/birdie/` | attractor: PIR, DFPlayer, trigger log, deep sleep |
| `firmware/src/tempo/` | six-region PIR envelope classifier |
| `firmware/src/counter_node/` | ToF or LED photodiode directional counter |
| `firmware/src/base_station/` | ESP-NOW collector, MQTT bridge, HTTP API |
| `simulator/server.py` | stdlib HTTP + SSE simulation of all four devices |
| `simulator/static/` | dashboard (vanilla JS, no build step) |
| `tools/hci_frame.py` | reference frame/legacy codec |
| `tools/hci_cli.py` | pyserial console helper |
| `tests/` | unittest suite (codec + simulator) |
| `docs/` | architecture, protocol, hardware, migration, deployment |
| `legacy/` | provenance only; original sources are in the PDF appendix |

## Firmware conventions

- All tunables live in `hci_config.h` as `HCI_*` macros with `#ifndef` guards so
  a build can override them with `-D`.
- The frame is 22 bytes, little endian, CRC-16/CCITT-FALSE. Do not change it
  without bumping `kFrameVersion` and updating `tools/hci_frame.py`.
- The trigger log must stay byte-compatible with the 2005 format (two 4-bit
  saturated buckets per byte). `dumpLegacy()` is the compatibility surface.
- Keep `loop()` non-blocking. Use `millis()` deadlines, not `delay()`, except
  during boot calibration.
- Device ids: base = 0, counter nodes 1-15, tempo = 101, birdies 1-15.
- Do not commit `firmware/include/secrets.h`.

## Simulator conventions

- `simulator/server.py` must stay stdlib-only. Do not add FastAPI/Flask.
- The simulation integrates in 50 ms slices (`Simulator._step`); the 300 ms
  crossing window depends on it. Do not collapse it to one step per tick.
- `snapshot()` is the API contract consumed by `static/app.js` and the tests.
- SSE is at `/events`; polling fallback is `/api/state`.
- Time scale is simulated seconds per real second (`speed`, default 10).

## Gotchas

- `Sleeping` is a macro in DFRobotDFPlayerMini. Use `Asleep`.
- Pololu VL53L1X uses `setMeasurementTimingBudget(us)`, not
  `setTimingBudgetInMs(ms)`.
- ESP-NOW needs `WiFi.setSleep(false)` and a shared channel.
- GPIO 34-36 are input-only; the deep-sleep wake pin must be an RTC GPIO (27).
- `HCI_MQTT_TLS` currently uses `setInsecure()`; pin a CA before production.
- The 2005 sources are not MIT-licensed. Do not copy them into `firmware/`.

## Before committing

```bash
python3 -m unittest discover -s tests -v
python3 -m py_compile simulator/server.py tools/*.py
cd firmware && pio run
```

All four firmware targets must build. The test suite must stay green.
