# Hardware

Every device is an ESP32 DevKitC (ESP32-WROOM-32, 4 MB flash). The pin maps
below match `firmware/lib/hci_core/include/hci_config.h`; change the macros if
you wire it differently.

## Bill of materials

Prices are indicative in USD, single quantity, 2026.

### Birdie (people attractor)

| Part | Qty | Notes | Cost |
|---|---:|---|---:|
| ESP32 DevKitC (WROOM-32) | 1 | 4 MB flash, USB | 6.00 |
| HC-SR501 PIR module | 1 | 5 V, 3.3 V output, adjustable delay | 2.00 |
| DFPlayer Mini MP3 | 1 | UART, onboard 3 W amplifier | 3.50 |
| microSD card | 1 | 8 GB, FAT32, `0001.mp3` | 4.00 |
| Speaker, 4 Ω 3 W | 1 | | 2.00 |
| 5 V 2 A supply | 1 | separate from the PIR rail | 6.00 |
| 1000 µF + 100 nF capacitors | 2 | decouple the DFPlayer | 0.50 |
| Enclosure | 1 | recess or plinth | 5.00 |

**Total ~ $29.**

### Tempo indicator

| Part | Qty | Notes | Cost |
|---|---:|---|---:|
| ESP32 DevKitC | 1 | | 6.00 |
| HC-SR501 or AM312 PIR | 1 | analog envelope on the output | 2.00 |
| MCP6002 rail-to-rail op-amp | 1 | optional buffer for the ADC | 0.80 |
| 5 V supply | 1 | | 6.00 |
| Enclosure | 1 | | 4.00 |

**Total ~ $19.**

### Counter node

| Part | Qty | Notes | Cost |
|---|---:|---|---:|
| ESP32 DevKitC | 1 | | 6.00 |
| VL53L1X ToF breakout | 2 | 3.3 V, I2C, address change via XSHUT | 10.00 |
| 4.7 kΩ resistors | 2 | I2C pull-ups | 0.10 |
| 18650 cell + TP4056 + 5 V boost | 1 | or a 5 V supply | 8.00 |
| Enclosure with 2 windows | 1 | 3D printed | 5.00 |

**Total ~ $29 per node.** The legacy LED photodiode backend saves ~ $18 per
node if you already have the 2005 analog board.

### Base station

| Part | Qty | Notes | Cost |
|---|---:|---|---:|
| ESP32 DevKitC | 1 | | 6.00 |
| 5 V 2 A supply | 1 | | 6.00 |
| Optional 0.96" OLED | 1 | I2C status display | 3.00 |

**Total ~ $12.**

A three-node installation is roughly **$130** in parts, against a 2005 budget
that was dominated by the Winbond voice chip and the 433 MHz radio pair.

## Pin maps

### Birdie

| Signal | GPIO | Direction | Notes |
|---|---:|---|---|
| PIR output | 27 | in | RTC GPIO, ext0 deep-sleep wake |
| DFPlayer RX | 17 | out | through 1 kΩ |
| DFPlayer TX | 16 | in | |
| DFPlayer BUSY | 26 | in | optional, pull-up |
| Status LED | 2 | out | onboard LED |

### Tempo indicator

| Signal | GPIO | Direction | Notes |
|---|---:|---|---|
| PIR analog envelope | 34 | in | ADC1_CH6, input only, 11 dB attenuation |
| Status LED | 2 | out | |

### Counter node (ToF backend)

| Signal | GPIO | Direction | Notes |
|---|---:|---|---|
| I2C SDA | 21 | bidir | 4.7 kΩ pull-up to 3.3 V |
| I2C SCL | 22 | bidir | 4.7 kΩ pull-up to 3.3 V |
| XSHUT sensor A | 25 | out | hold low to change address |
| XSHUT sensor B | 33 | out | |
| Battery sense | 36 | in | 100 kΩ / 100 kΩ divider |
| Button | 0 | in | onboard BOOT, optional reset |

Sensor A is brought up first and moved to `0x30`; sensor B then comes up at
the default `0x29` and is moved to `0x31`.

### Counter node (LED photodiode backend)

| Signal | GPIO | Direction | Notes |
|---|---:|---|---|
| LED A amplifier | 34 | in | ADC1_CH6 |
| LED B amplifier | 35 | in | ADC1_CH7 |

Reverse-bias each LED into the virtual ground of a transimpedance amplifier
(e.g. TLV274 or MCP6002) and feed the output to the ADC. The 2005 schematic in
Appendix B of the report still applies.

### Base station

No external pins beyond USB power. Optional OLED on GPIO 21/22.

## Wiring notes

- **PIR modules.** HC-SR501 outputs 3.3 V logic at 5 V supply, which is safe for
  the ESP32. Give the PIR its own 5 V feed and a 100 µF capacitor; the 2005
  report documents a false trigger caused by the voice chip's current draw.
- **DFPlayer.** Power it from 5 V, not 3.3 V. Put 1000 µF across VCC/GND and a
  100 nF close to the chip. Route TX through 1 kΩ into the DFPlayer RX. Keep the
  speaker wires twisted and away from the PIR.
- **VL53L1X.** The breakouts are 3.3 V only. If you use long cables, add a
  100 µF at each sensor. The XSHUT sequence in `CounterSensors::begin()` is
  required when two sensors share a bus.
- **Battery divider.** GPIO 36 is input-only and has no internal pull-up. Use
  equal 100 kΩ resistors and set `HCI_BATTERY_DIVIDER` to 2.0. Calibrate
  `analogReadMilliVolts()` against a multimeter once per board.
- **Antenna.** Keep the ESP32 antenna clear of metal and of the PIR. Do not
  mount the board inside a metal enclosure without an external antenna.

## Calibration

### Tempo baseline

The firmware calibrates automatically at boot (400 samples). To recalibrate in
place, send `c` on the serial console. The baseline is in 8-bit ADC units; a
museum PIR typically settles between 60 and 110.

If the reading saturates at 0 or 255, check the PIR supply and the ADC
attenuation. `HCI_TEMPO_BIN1/2/3` set the region edges (4/9/15 by default).

### Counter sensitivity

- **ToF:** set `HCI_TOF_THRESHOLD_MM` (default 900 mm) so a person at the
  crossing line is inside the threshold and the background is outside. Use the
  serial `1` command to watch `rawA/rawB`.
- **LED photodiode:** `3` recalibrates the baseline. `HCI_LDR_SENSITIVITY`
  (default 10 %) sets the trigger band. The original firmware used 5 % with a
  4-sample debounce; 10 % is more forgiving with modern LEDs.

### Birdie trigger log

The log window defaults to 10:00-17:00. Change it with `4 <hh>` and `5 <hh>` on
the serial console. The 1260-byte ring holds three days of 30-second buckets,
saturated at 15 triggers per bucket.

## Power budget

| Device | Idle | Active | Notes |
|---|---:|---:|---|
| Birdie | 0.35 W | 1.6 W | deep sleep ≈ 0.05 W |
| Tempo | 0.6 W | 0.6 W | always on |
| Counter node | 0.7 W | 0.9 W | ToF ranging |
| Base station | 0.9 W | 1.2 W | Wi-Fi + MQTT |

A 10 000 mAh USB power bank runs a counter node for roughly 30 hours. For a
multi-day install, use mains power or a 20 W solar panel with a 12 V battery.

## Mounting

- **Counter node:** mount the two ToF sensors 3-4 ft above the floor, pointing
  across the walkway. For entrance counting, mount overhead so the fields look
  down and two people crossing in opposite directions can be separated. Keep
  the two fields about 10 cm apart along the direction of travel.
- **Birdie:** place it in a recess or behind a plinth at 1-1.5 m, with the
  speaker facing the visitor path. Leave the PIR visible.
- **Tempo:** mount at eye level next to the artwork, angled across the viewing
  area, not at the artwork itself.
- **Base station:** central, within ESP-NOW range of every node (about 30-70 m
  indoors depending on walls), near a mains outlet and the MQTT broker's Wi-Fi.
