# Legacy project (2005)

BirdieNet is a rewrite of a 2005 Cornell University Master of Engineering
design project. This folder records the provenance of that work. It does not
relicense it.

## Original work

**Wireless People Counting Sensor Network, People Attractor, and Tempo
Indicator**

A Design Project Report presented to the Engineering Division of the Graduate
School of Cornell University in partial fulfillment of the requirement for the
degree of Master of Engineering.

| | |
|---|---|
| Authors | Arun Israel (Electrical and Computer Engineering) |
| | Eric Chieh-Yin Lee (Computer Science) |
| Advisor | Dr. Bruce R. Land |
| Client | Kirsten Boehner, Cornell HCI Group |
| Degree date | May 2005 |

The full report, including the original AVR source code and the Java serial
bridge, is in [`../HCI_ResearchReport_Final.pdf`](../HCI_ResearchReport_Final.pdf).
Appendix E (starting around page 56) contains:

- `Birdies` - the ATmega32 attractor firmware (PIR, Winbond ISD2560P, trigger
  log, Birdy Manager serial menu).
- `People Counter Base Station` - the ATmega32 base station (Manchester
  decoder, 4-byte packet, discovery / count / reset).
- `People Counter Node` - the ATmega32 node (LED photodiodes, ADC state
  machine, ack packets).
- `Tempo Indicator` - the ATmega32 PIR envelope classifier.
- `CloudControl.java` - the Java `javax.comm` bridge that turned tempo data
  into Macromedia Director keystrokes.

## Why the sources are not copied here

The 2005 sources are the authors' work and are not covered by the MIT license
that applies to BirdieNet. Rather than relicense them, this repository keeps
them in the original report and documents how each part maps to the ESP32
rewrite. If you are a rights holder and want a file removed or a copy added,
open an issue.

## Where each part went

| 2005 component | BirdieNet |
|---|---|
| `Birdies` firmware | `firmware/src/birdie/` |
| Base station firmware | `firmware/src/base_station/` |
| Node firmware | `firmware/src/counter_node/` |
| Tempo indicator firmware | `firmware/src/tempo/` |
| Shared parity/packet code | `firmware/lib/hci_core/` (CRC-16 frame) |
| `CloudControl.java` | MQTT + `simulator/static/app.js` |
| HyperTerminal menus | serial menus in each `main.cpp` |
| Trigger log format | `hci::TriggerLog` (byte-compatible) |

See [`../docs/MIGRATION.md`](../docs/MIGRATION.md) for the function-by-function
mapping and the behaviour parity matrix.

## Reading the original

Extract the report text and go to Appendix E:

```bash
python3 - <<'PY'
from pypdf import PdfReader
reader = PdfReader("HCI_ResearchReport_Final.pdf")
for i, page in enumerate(reader.pages):
    text = page.extract_text() or ""
    if "Appendix E" in text or "Birdies" in text:
        print(f"--- page {i + 1} ---")
        print(text)
PY
```

The report is also the best source for the museum deployment context, the
sensor evaluation, and the measured results.
