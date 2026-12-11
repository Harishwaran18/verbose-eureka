# Architecture

BirdieNet is four small ESP32 programs and one shared library. This document
describes how they fit together, the state machines they run, and the timing
and power model behind them.

## System overview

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
    BS -- HTTP :80 --> UI[Base station page]
    BR --> DASH[Dashboard / notebooks]
    BR --> MEDIA[Museum media controller]

    B -. optional MQTT .-> BR
    T -. optional MQTT .-> BR
    N1 -. optional MQTT .-> BR
```

Two transports are used on purpose:

- **ESP-NOW** is the node-to-base link. It is connectionless, has no router in
  the path, and wakes nothing up. It replaces the 2005 433 MHz AM link.
- **MQTT** is the site-to-consumer link. It carries JSON, survives reconnects,
  and is where TLS and authentication live.

A device publishes on both when Wi-Fi is available. The base station is the only
device that must be on Wi-Fi, because it owns the MQTT bridge and the HTTP API.

## Device roles

| Device | Sense | Act | Transport | Power |
|---|---|---|---|---|
| Birdie | PIR motion | MP3 bird song | ESP-NOW + MQTT | 5 V mains, deep sleep |
| Tempo | PIR analog envelope | none | ESP-NOW + MQTT | 5 V mains |
| Counter node | 2x ToF (or 2x LED photodiode) | none | ESP-NOW + MQTT | 5 V or 3.7 V Li-ion |
| Base station | ESP-NOW frames | MQTT + HTTP | Wi-Fi | 5 V mains |

## Birdie state machine

The attractor keeps the exact behaviour of the 2005 firmware. The only
differences are that the song is an MP3 file and the device can sleep.

```mermaid
stateDiagram-v2
    [*] --> Quiet
    Quiet --> Singing: no motion for 120 s
    Singing --> Quiet: motion detected
    Singing --> Sleeping: sang for 600 s
    Sleeping --> Quiet: motion detected
    Sleeping --> [*]: 1800 s with no motion (deep sleep, PIR wake)
    Quiet --> Quiet: motion resets the timer
```

| Parameter | 2005 | BirdieNet | Config |
|---|---|---|---|
| Quiet timeout | 120 s | 120 s | `HCI_BIRDIE_QUIET_MS` |
| Maximum sing | 600 s | 600 s | `HCI_BIRDIE_SING_MS` |
| Sleep delay | 720 s (includes quiet) | 1800 s | `HCI_BIRDIE_SLEEP_MS` |
| Song | 1 min analog loop | MP3 loop | `HCI_BIRDIE_TRACK` |
| Wake source | PIR ADC threshold | PIR digital + ext0 | `HCI_PIN_PIR` |

The 2005 sleep timer was 720 s measured from the last motion, which overlapped
the 120 s quiet timer. BirdieNet measures 1800 s from the start of sleep, which
keeps the bird quiet for 30 minutes after a visit instead of 12. Set
`HCI_BIRDIE_SLEEP_MS` to 720000 to reproduce the original exactly.

### Trigger log

Every 30 seconds the birdie records the number of PIR rising edges into one
bucket. Buckets are saturated at 15 and packed two per byte, so one byte covers
one minute and 1260 bytes cover three 7-hour days:

```text
byte 0: [ high nibble: 10:00:30-10:01:00 | low nibble: 10:00:00-10:00:30 ]
byte 1: [ high nibble: 10:01:30-10:02:00 | low nibble: 10:01:00-10:01:30 ]
...
```

`TriggerLog::dumpLegacy()` prints the same `low high |` pairs that the 2005
`dumpCountToSerial()` printed. `dumpCsv()` adds absolute bucket indices and
epochs for modern analysis.

## Tempo indicator

The PIR output is sampled every 10 ms on a 12-bit ADC. The sample is reduced to
8-bit units to stay comparable with the 2005 dataset, then classified against a
slowly moving baseline:

```text
                 slowH   midH   fastH   | deadband |   fastL   midL   slowL
   ----------------|-------|-------|-----( baseline )----|-------|-------|----
                -BIN3  -BIN2  -BIN1       0       +BIN1  +BIN2  +BIN3
```

- The baseline is an EWMA (`alpha = 0.01`) that only updates while the signal is
  inside the deadband, so a visitor does not drag the reference along.
- Each 5-second window produces the six counters, a peak slope in 8-bit units
  per second, and a 0-100 `speed_score`.
- The serial line `slowH .. midL ..` is byte-for-byte compatible with the
  original `CloudControl.java` parser.

The peak-slope score is the improvement the 2005 report proposed: instead of
only counting threshold crossings, the firmware measures how fast the envelope
moves.

## Counter node

```mermaid
stateDiagram-v2
    [*] --> NoMotion
    NoMotion --> PossibleForward: channel A only
    NoMotion --> PossibleBackward: channel B only
    PossibleForward --> Forwards: channel B within 300 ms
    PossibleForward --> NoMotion: 300 ms timeout
    PossibleBackward --> Backwards: channel A within 300 ms
    PossibleBackward --> NoMotion: 300 ms timeout
    Forwards --> NoMotion: both clear, count += 1
    Backwards --> NoMotion: both clear, count -= 1
```

`CounterSensors` hides the physical backend:

| Backend | Build flag | How it triggers |
|---|---|---|
| VL53L1X time-of-flight | `HCI_SENSOR_TOF=1` | distance below `HCI_TOF_THRESHOLD_MM` |
| LED photodiode | `HCI_SENSOR_TOF=0` | ADC outside 10 % of a calibrated baseline |

Both backends debounce four consecutive samples before reporting a trigger,
matching `REAL_TRIGGER = 4` in the original node firmware. The count is stored
in NVS every two seconds and restored on boot, so a power cycle does not lose
the day's total.

## Base station

```mermaid
sequenceDiagram
    participant BS as Base station
    participant N as Node
    BS->>N: Discovery (broadcast, x3)
    N-->>BS: AckDiscovery {count, health}
    BS->>N: Count (broadcast)
    N-->>BS: AckCount {count, battery_mv}
    BS->>N: Reset (broadcast)
    N-->>BS: AckReset {0, battery_mv}
```

The base station keeps a 15-entry node table, marks a node alive on any frame,
and republishes the whole table every 5 seconds. It also keeps the 2005
schedule:

- Count every 10 minutes.
- Reset every 24 hours (measured from boot; use an NTP-aligned job if you need
  midnight exactly).

## Timing budget

| Loop | Period | Notes |
|---|---|---|
| Birdie sensor poll | 20 ms | PIR debounce 30 ms |
| Birdie bucket | 30 s | saturating 4-bit count |
| Tempo sample | 10 ms | 12-bit ADC, 8-bit classifier |
| Tempo report | 5 s | JSON + legacy serial line |
| Counter sensor poll | 20 ms | ToF continuous at 50 ms |
| State report | 5 s (counter nodes 10 s) | MQTT retained |
| Heartbeat | 60 s | ESP-NOW + battery |
| Base auto-count | 10 min | legacy interval |
| Base auto-reset | 24 h | legacy interval |

## Failure handling

| Failure | Behaviour |
|---|---|
| Wi-Fi down | ESP-NOW keeps working; MQTT reconnects with 5 s backoff |
| MQTT down | Frames still collected; retained state published on reconnect |
| Node offline | Base keeps last count but marks `alive: false` after discovery |
| Corrupt frame | CRC-16 rejects it; no state change |
| Sensor init failure | Node publishes `healthy: false` and keeps running |
| Power loss | Count and trigger log restore from NVS/LittleFS |
| Clock not synced | `epoch` is 0; local bucket logging waits for SNTP |

## Why these choices

- **ESP-NOW over LoRa or BLE mesh.** The museum has Wi-Fi coverage and the
  nodes are mains-powered. ESP-NOW is the lowest-latency, lowest-overhead link
  that still works without a broker. LoRa would add cost and reduce payload
  size for no benefit at these distances.
- **MQTT over HTTP polling.** The museum's media controller and research
  notebooks can subscribe without knowing device addresses. Retained topics
  give a new subscriber the current state immediately.
- **ToF over LED photodiodes.** Two ToF sensors give a clean directional
  trigger that is independent of clothing and background colour, and they can
  distinguish simultaneous opposite-direction crossings when mounted overhead.
- **Packed 4-bit log.** Old and new datasets stay comparable. The cost is a
  saturation at 15 triggers per 30 seconds, which the 2005 report already
  argued is enough for a museum.
- **No cameras, no identity.** Presence is measured with PIR, ToF and light.
  Nothing in the data model can identify a person.
