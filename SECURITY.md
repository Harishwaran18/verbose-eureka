# Security Policy

## Supported versions

| Version | Supported |
|---------|-----------|
| 2.x (ESP32) | Yes |
| 1.x (Mega32, `legacy/`) | No - historical reference only |

## Reporting a vulnerability

Do **not** open a public issue for a security problem. Use GitHub's private
vulnerability reporting:

<https://github.com/Harishwaran18/verbose-eureka/security/advisories/new>

Please include the affected target (`birdie`, `tempo`, `counter_node`,
`base_station`, simulator, or tooling), firmware version, and reproduction
steps. We aim to acknowledge reports within 5 working days.

## Threat model

A deployment is a museum or gallery with a small number of battery- or
mains-powered ESP32 devices on a private network. The assets we protect are:

1. **Visitor privacy.** The system must never identify individuals.
2. **Device integrity.** A compromised node must not be able to take over the
   base station or flash arbitrary firmware.
3. **Data integrity.** Counts shown to curators and researchers must be
   trustworthy.
4. **Credentials.** Wi-Fi and MQTT secrets must not leak from a stolen device.

Out of scope: physical destruction of a device, denial of service by RF jamming,
and attacks that require the attacker to already control the Wi-Fi network.

## Design controls

- **No identity data.** Sensors are PIR, time-of-flight and photodiode only. No
  cameras, no Wi-Fi/BLE MAC collection, no audio recording.
- **Transport.** ESP-NOW frames carry a CRC-16 and a versioned header. MQTT is
  expected to run over TLS (`HCI_MQTT_TLS`) with per-site credentials.
- **Credentials.** Wi-Fi and MQTT secrets can live in NVS (preferred) or in a
  git-ignored `secrets.h`. The NVS values override the compile-time defaults. A
  `secrets.h.example` template is provided; real `secrets.h` files are ignored
  by git.
- **OTA.** OTA is password-protected with ArduinoOTA. Production builds should
  add signed images, Secure Boot v2, and Flash Encryption; this repository
  documents the steps but does not ship signing keys.
- **Least privilege.** MQTT ACLs should let each device publish only under its
  own `hci/<site>/<role>/<id>/` prefix and read only the command topic it
  needs.

## Hardening checklist for a real installation

- [ ] Unique Wi-Fi PSK and MQTT credentials per site, stored in NVS.
- [ ] MQTT over TLS with certificate validation; disable anonymous access.
- [ ] `HCI_ENABLE_OTA=1` with signed images only, or OTA disabled entirely.
- [ ] Secure Boot v2 + Flash Encryption enabled for production units.
- [ ] Base station on a dedicated VLAN with no inbound internet exposure.
- [ ] Serial console disabled or physically inaccessible after commissioning.
- [ ] Signage explaining that anonymous presence is measured.
- [ ] Retention policy: presence logs deleted after the research window.

## Known limitations

- ESP-NOW is not encrypted in this project. Treat the RF link as a
  private-network transport: use a dedicated channel or VLAN, and keep the
  devices physically inaccessible. If you need encryption, switch the
  request/response traffic to encrypted unicast peers (`esp_now_set_pmk()` plus
  `peer.lmk`); broadcast discovery cannot be encrypted.
- The simulator is a demo and has no authentication. Do not expose it to the
  public internet.
- The 2005 legacy sources are not included in this repository and are not
  hardened. See `legacy/README.md` for provenance.
