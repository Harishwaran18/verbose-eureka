# Contributing to BirdieNet

Thanks for taking the time to contribute. BirdieNet is an ESP32 rewrite of a
2005 Cornell HCI installation: a people attractor ("birdie"), a tempo indicator,
and a wireless people-counting sensor network. Everything here is open source
and contributions of code, hardware notes, documentation, and field reports are
welcome.

Please read the [Code of Conduct](CODE_OF_CONDUCT.md) before participating.

## Ways to contribute

- **Firmware** - new sensor backends, power optimisation, protocol work.
- **Hardware** - PCB layouts, enclosure designs, antenna tuning, BOM updates.
- **Docs** - wiring diagrams, deployment notes, translations.
- **Data / research** - anonymised presence datasets and analysis notebooks.
- **Bug reports** - especially field reports from a real deployment.

## Development setup

### Live simulator (no hardware needed)

```bash
git clone https://github.com/Harishwaran18/verbose-eureka.git
cd verbose-eureka
make demo            # serves http://localhost:12000
```

The simulator is pure Python 3.10+ standard library. It models the full system
and is the fastest way to iterate on the dashboard or protocol ideas.

### Firmware

```bash
pip install platformio
cd firmware
pio run                       # build every device target
pio run -e birdie -t upload   # flash one target
pio device monitor            # 115200 baud
```

Targets: `birdie`, `tempo`, `counter_node`, `base_station`.

### Tests and linting

```bash
make test                     # Python unit tests (frame codec + simulator)
make lint                     # clang-format check + ruff (if installed)
```

## Branching and commits

- Branch from `main`: `feat/<topic>`, `fix/<topic>`, `docs/<topic>`.
- Use [Conventional Commits](https://www.conventionalcommits.org/):
  `feat(birdie): wake on PIR level change`, `fix(protocol): reject short frames`.
- Keep pull requests focused. One logical change per PR.
- Describe **what** changed, **why**, and **how you tested it** (hardware used,
  measurements, screenshots of the dashboard).

## Coding style

- C++: 4-space indent, `clang-format` (LLVM base, 100 columns), `snake_case`
  functions, `PascalCase` types, `kConstant` constants. No dynamic allocation in
  hot paths. ISRs stay short; queue work to `loop()`.
- Python: PEP 8, `ruff` defaults, type hints on public functions.
- Web: vanilla ES2020 modules, no build step, no third-party CDN at runtime.
- Documentation: Markdown, one sentence per line is fine, wrap at ~100 columns.

## Hardware contributions

If you add a sensor or board, include:

1. A wiring table (GPIO, voltage, pull-ups, notes) in `docs/HARDWARE.md`.
2. A `platformio.ini` env or a documented `build_flags` switch.
3. Measured current draw and, for sensors, the calibration procedure.
4. A note on whether it works with the default 3.3 V logic.

## Privacy and ethics

This project measures **presence**, not people. Do not add cameras, face
recognition, MAC-address tracking, or any feature that can identify an
individual. Deployments in public spaces must be signposted. See
[SECURITY.md](SECURITY.md) for the threat model.

## Pull request checklist

- [ ] Tests pass (`make test`) and firmware builds (`cd firmware && pio run`).
- [ ] Docs updated for any user-visible change.
- [ ] No credentials, keys, or personal data committed.
- [ ] `CHANGELOG.md` updated under `Unreleased`.
- [ ] Commits signed off (`git commit -s`) if you can.

## Release process

1. Update `CHANGELOG.md` and the version in `firmware/lib/hci_core/include/hci_version.h`.
2. Tag `vX.Y.Z` on `main`.
3. CI builds all targets and publishes the `.bin` artifacts.
4. OTA manifests are regenerated from the tagged build.
