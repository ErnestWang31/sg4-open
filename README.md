# SG4 Strain Gauge Interface

An open-hardware 4-channel USB strain gauge interface: Raspberry Pi RP2040, TI ADS131M08 24-bit simultaneous-sampling ADC (up to 8 kSPS per channel), selectable bridge excitation (1.204 V / 2.528 V), on-board quarter/half/full-bridge completion and shunt calibration, and a zero-dependency browser logger.

![SG4 Rev E board: 4-layer ENIG PCB with four 6-way strain gauge channels, RP2040, ADS131M08, USB-C, Qwiic, and microSD (KiCad 3D render)](docs/img/sg4-revE-hero.png)

*3D render of the Rev E board from the KiCad files in this repository (J10 trigger/IO and J13 auxiliary headers are shown for location and are unpopulated in the default assembly BOM; USB-C, ADS131M08, and microSD bodies are omitted by KiCad's stock 3D model set).*

> **Status: first Rev E prototype, not yet tested on physical hardware.** Follow the bench checks in [`docs/FIRST_POWER_UP.md`](docs/FIRST_POWER_UP.md) before connecting gauges. **Never connect an external voltage source to the gauge terminals** — they are for passive strain gauges and load cells only.

## What you need to build one

| You make or order | From |
|---|---|
| 1 assembled PCB (Rev E, 4-layer, 100 x 68 mm, 1.6 mm, 1 oz, ENIG, plugged vias, top-side assembly) | [`fab/`](fab/): Gerbers zip, BOM (43 lines), placement file (CPL, 144 parts) |
| USB-C cable (data-capable) | Standard off-the-shelf |
| Strain gauges (120 Ω or 350 Ω) or load cell, plus 24–18 AWG lead wire | Off-the-shelf; see [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md) |
| Optional expansion headers (2x5 2.54 mm) for J10 (`TRIG/IO`) and J13 (`AUX`) | Unpopulated by default; hand-solder if needed |

No custom enclosure is required — the board includes four M3 mounting holes and four cable strain-relief slots with adjacent shield pads (`SHLD`).

## Build and bring-up steps

1. Order the PCB and top-side assembly from the files in [`fab/`](fab/) (4-layer, 1.6 mm FR-4, 1 oz copper, ENIG finish, green soldermask, 0.3 mm minimum drill, plugged vias).
2. Build the RP2040 firmware from source in [`firmware/`](firmware/README.md) using `pico-sdk` 2.x to produce `sg4-firmware.uf2`.
3. [**First power-up and flashing**](docs/FIRST_POWER_UP.md): inspect the board, check rails at the test pads, flash `sg4-firmware.uf2` over USB-C, and verify the ADC and excitation.
4. [**User guide**](docs/USER_GUIDE.md): wire quarter, half, or full bridges, open [`web/sg4-logger.html`](web/sg4-logger.html) in Chrome or Edge, run the built-in shunt wiring check, and log CSV data.

![SG4 Rev E top view](docs/img/sg4-revE-top.png)

*Rev E board, top view (KiCad 3D render).*

![SG4 Rev E bottom view](docs/img/sg4-revE-bottom.png)

*Rev E board, bottom view with the channel wiring reference table.*

![SG4 browser logger in Demo mode](docs/img/sg4-logger-demo.png)

*Single-file Web Serial logger (`web/sg4-logger.html`) running in Demo mode: live plot, per-channel bridge settings, and automated 100 kΩ shunt wiring check.*

## Design at a glance

- **MCU:** Raspberry Pi RP2040 clocked from a 12 MHz crystal (ABM8-272-T3) with 2 MB QSPI flash (GD25Q16ESIGR), running at 131 MHz and driving the ADC master clock at 8.1875 MHz on GPIO21.
- **ADC:** TI ADS131M08IPBSR 8-channel simultaneous 24-bit delta-sigma converter with internal 1.2 V reference. Channels 0–3 read strain bridges 1–4; channel 4 continuously monitors the bridge excitation voltage for ratiometric (mV/V) readings; channels 5–7 are brought out to the optional filtered auxiliary header (`J13`).
- **Four bridge channels (`CH1`–`CH4`):** 6-way 3.5 mm screw terminals (`EX+`, `S+`, `Q120`, `Q350`, `S-`, `EX-`) with on-board 0.1 % 25 ppm/°C completion resistors (120 Ω and 350 Ω), TMUX1511-switched 1 kΩ + 1 kΩ half-bridge midpoints, and 100 kΩ 0.1 % shunt calibration resistors.
- **Selectable bridge excitation:** SGM2019-ADJ + AO3400A, booting at a safe 1.204 V default (`exc_sel 0`, for plastics, composites, and small grids) or software-selectable 2.528 V (`exc_sel 1`, for metal parts), with automatic short-circuit shutdown and an `EXC` indicator LED.
- **Protection:** USB-C VBUS eFuse/OVP (TI TPS259533DSGR, 5.7 V clamp, ~0.65 A limit), bidirectional TVS (`SMF6.0CA`), RC snubber, and ultra-low-leakage ESD arrays (`TPD4E1U06DBVR`) on USB and all four gauge channels.
- **Interfaces:** USB-C (Web Serial CDC), `BOOT` and `RESET` buttons, `PWR`/`STAT`/`EXC` LEDs, Qwiic I2C header (`J11`), microSD card slot (`J12`), and unpopulated `TRIG/IO` (`J10`) and `AUX` (`J13`) headers.

## Repository layout

| Path | Contents |
|---|---|
| `hw/` | KiCad 10 project: 5-sheet schematic, 4-layer board, project symbols and footprints, `tools/make_fab.sh` |
| `fab/` | Rev E Gerbers + drill zip, BOM, CPL, and assembler rotation offset table |
| `firmware/` | RP2040 C firmware (`pico-sdk` 2.x), board header, and host C / JS decoder tests |
| `web/` | Single-file offline Web Serial logger (`sg4-logger.html`) and Demo-mode browser test |
| `docs/` | First power-up guide, user guide, firmware/wire-protocol specification, and images |

To regenerate the fabrication files you need [KiCad 10](https://www.kicad.org/) (`kicad-cli`) and Python 3; run `sh hw/tools/make_fab.sh` from the repository root.

## License

[MIT](LICENSE) for the original work here. Third-party parts, trademarks, tools, and omitted vendor files are listed in [`NOTICE.md`](NOTICE.md).
