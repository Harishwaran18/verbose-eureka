# Migration guide: Mega32 (2005) → ESP32 (2026)

This document maps the original ATmega32 design to BirdieNet and records the
behaviour that was deliberately preserved, the parts that were replaced, and
the traps found during the port.

## Platform

| | ATmega32 (2005) | ESP32-WROOM-32 (2026) |
|---|---|---|
| Core | 8-bit AVR, 16 MHz | dual-core Xtensa LX6, 240 MHz |
| SRAM | 2 KB | 520 KB |
| Flash | 32 KB | 4 MB |
| ADC | 8-bit, 6 channels | 12-bit, 18 channels |
| Timers | 8/16-bit | 64-bit `esp_timer` + 4 timers |
| Non-volatile | 1 KB EEPROM | NVS + LittleFS |
| Radio | 433 MHz AM + Manchester | Wi-Fi / ESP-NOW |
| Audio | Winbond ISD2560P analog | DFPlayer Mini MP3 |
| Sleep | idle / power-down | light sleep + deep sleep |
| Toolchain | CodeVisionAVR | PlatformIO + Arduino core |
| Debug | STK-500, LEDs, serial | USB serial, OTA, HTTP, MQTT |

## Peripheral mapping

| 2005 | BirdieNet | File |
|---|---|---|
| `TIM1_COMPA` 1 Hz tick | `millis()` + bucket timer | `src/birdie/main.cpp` |
| `TIM0_COMP` 1 ms tick | `millis()` + `delay()` | all |
| `ADMUX` / `ADCSRA` PIR read | `analogRead()` + attenuation | `src/tempo/main.cpp` |
| `ADMUX` LED channels | `analogRead()` (LDR backend) | `lib/hci_core/src/hci_sensor.cpp` |
| `eeprom recStartingHour` | NVS `DeviceConfig` | `lib/hci_core/src/hci_settings.cpp` |
| `triggerTimeArray[1400]` | `TriggerLog` ring, 1260 bytes | `lib/hci_core/src/hci_log.cpp` |
| `USART_RXC` serial menu | line reader in `loop()` | each `main.cpp` |
| `INT0` Manchester decoder | ESP-NOW receive callback | `lib/hci_core/src/hci_net.cpp` |
| `TIM0_COMP` transmitter | `esp_now_send()` | `lib/hci_core/src/hci_net.cpp` |
| `sleep` + ADC wake | `esp_deep_sleep_start()` + ext0 | `src/birdie/main.cpp` |
| `CloudControl.java` | MQTT + dashboard | `simulator/`, docs |

## Function-by-function

| 2005 function | BirdieNet equivalent |
|---|---|
| `cmpA_overflow()` (birdie) | bucket branch in `loop()` |
| `triggerCountToArray()` | `TriggerLog::recordBucket()` |
| `dumpCountToSerial()` | `TriggerLog::dumpLegacy()` |
| `calcArrayUsage()` | `kBucketsPerDay`, `kLogBuckets` constants |
| `startPlayState()` | `startSinging()` / `stopSinging()` |
| `ADCStateMachine()` | `DirectionalCounter::update()` |
| `ADCCompare()` | `CounterSensors::update()` |
| `ADCInitAvg()` | `CounterSensors::recalibrate()` |
| `ADCAverageUpdate()` | EWMA baseline in `src/tempo/main.cpp` |
| `create_dsc_packet()` etc. | `Frame` construction in `src/base_station/main.cpp` |
| `send_and_wait_packet()` | `broadcastCommand()` + ack callback |
| `parity()` / `addParityBit()` | `crc16Ccitt()` |
| `checkPacketIntegrity()` | `decodeFrame()` CRC check |
| `menu()` | `printMenu()` in each device |
| `processTasks()` | serial command handlers |
| `CloudControl.serialEvent()` | MQTT consumer / `simulator/static/app.js` |

## Behaviour parity

| Behaviour | Status | Notes |
|---|---|---|
| 120 s quiet before song | preserved | `HCI_BIRDIE_QUIET_MS` |
| 600 s maximum song | preserved | `HCI_BIRDIE_SING_MS` |
| Motion stops song | preserved | |
| Sleep after inactivity | preserved, changed | 1800 s from sleep start vs 720 s from last motion |
| 30 s trigger buckets | preserved | |
| 4-bit saturation at 15 | preserved | |
| Two buckets per byte | preserved | `dumpLegacy()` byte-compatible |
| 10:00-17:00 window | preserved | configurable |
| Three-day capacity | preserved | 1260 bytes |
| Six tempo regions | preserved | |
| Tempo serial line | preserved | `slowH .. slowL` |
| 5 s tempo report | preserved | |
| 300 ms crossing window | preserved | |
| 4-sample trigger debounce | preserved | `HCI_TRIGGER_DEBOUNCE` |
| Discovery / count / reset | preserved | |
| 3 discovery retries | preserved | |
| 10 min auto-count | preserved | |
| 24 h auto-reset | preserved | measured from boot |
| 15-node limit | preserved | `HCI_MAX_NODES` |
| 7-bit fields + parity | replaced | 16-bit fields + CRC-16 |
| 433 MHz Manchester | replaced | ESP-NOW |
| Hard-coded node id | replaced | NVS `node_id` |
| Free-running clock | replaced | SNTP + `epoch` |

## Data compatibility

- **Trigger log.** The 1260-byte ring uses the same layout as
  `triggerTimeArray`: low nibble = first 30 seconds, high nibble = second 30
  seconds, saturated at 15. `dumpLegacy()` prints the same `low high |` pairs,
  so existing analysis scripts keep working.
- **Tempo line.** `slowH midH fastH fastL midL slowL` is unchanged, so
  `CloudControl.java` can still parse the serial output.
- **Count range.** The old 14-bit split is gone; the full `int16` range is
  larger than the original, so no dataset loses resolution.
- **Timestamps.** New logs carry `epoch` per bucket; old logs did not. Use the
  first bucket's epoch plus 30 s per index to reconstruct.

## Traps found during the port

1. **`Sleeping` is a macro in DFRobotDFPlayerMini.** Naming an enumerator
   `Sleeping` expands to `2` and breaks the parse. BirdieNet uses `Asleep`.
2. **VL53L1X API naming.** The Pololu library exposes
   `setMeasurementTimingBudget(us)`, not `setTimingBudgetInMs(ms)`.
3. **ESP-NOW needs `WiFi.setSleep(false)`.** With modem sleep enabled, unicast
   replies are missed. The helper sets it in `beginWifi()`.
4. **ESP-NOW channel.** Nodes and base must share a channel. If the base joins
   an AP, the channel follows the AP; otherwise set it explicitly.
5. **PIR and DFPlayer share a supply badly.** The 2005 report already noted
   false PIR triggers when the voice chip draws current. Keep the 5 V rail
   decoupled and give the PIR its own regulator if needed.
6. **`gpio 34-36` are input-only.** No internal pull-ups; use external ones.
7. **Deep-sleep wake pin must be an RTC GPIO.** GPIO 27 works; GPIO 34 does
   not support ext0 wake.
8. **LittleFS wear.** The birdie log saves every five minutes, not every
   bucket. Saving every 30 s would wear flash unnecessarily.
9. **Time zone.** `configTime(0,0,...)` gives UTC. Call `setenv("TZ", ...)` and
   `tzset()` before using `localtime_r()` for the 10:00-17:00 window.
10. **Simulation time step.** A 300 ms crossing window needs a step smaller
    than 300 ms; the simulator integrates in 50 ms slices.

## Porting checklist for a new sensor

1. Add the pin macros to `hci_config.h`.
2. Add a backend behind a `HCI_SENSOR_*` build flag in `hci_sensor.h`.
3. Keep the `triggered(channel)` contract so `DirectionalCounter` is unchanged.
4. Add a PlatformIO env or a `build_flags` switch.
5. Document the wiring and calibration in `docs/HARDWARE.md`.
6. Measure current draw and add a note to the power budget.
7. Add a test that exercises the state machine with the new backend's boolean
   output.

## What was intentionally not ported

- The LCD driver (commented out in the 2005 birdie code). The ESP32 uses the
  serial console, MQTT, and HTTP instead.
- The Winbond voice chip's record mode. The DFPlayer plays MP3 files; change
  the track by replacing `0001.mp3` on the SD card.
- The `keypad` variables in the tempo firmware. They were unused in 2005.
- The Java `Robot` key injection. The dashboard and MQTT replace it; a museum
  media controller can subscribe to `hci/<site>/tempo/<id>/state`.
