# Notices and third-party content

Original work in this repository (KiCad schematic and board, fabrication scripts, RP2040 firmware, browser logger page, host tests, and documentation) is © 2026 Ernest Wang under the MIT License (see `LICENSE`).

## Not redistributed here
- **Tools and SDKs** (not included, used to build): [KiCad 10](https://www.kicad.org/) (GPL-3.0+), [Raspberry Pi pico-sdk](https://github.com/raspberrypi/pico-sdk) (BSD-3-Clause) with TinyUSB (MIT), CMake, Ninja, Arm GNU Toolchain, Python, Node.js.
- **Vendor material left out:** component datasheets, vendor 3D models (`sg4.3dshapes/`), and full-board 3D exports (`hw/sg4.step`, `hw/sg4.wrl`). These embed third-party component models; regenerate the board STEP locally with `kicad-cli pcb export step` if needed.
- **Prebuilt firmware binary:** not checked in; build `sg4-firmware.uf2` from `firmware/` using `pico-sdk` (see [`firmware/README.md`](firmware/README.md)).

## Items to be aware of
- **Footprints and symbols** (`hw/sg4.pretty`, `hw/sg4.kicad_sym`): project footprints were created from vendor datasheet dimensions or adapted from the official KiCad library (CC-BY-SA 4.0 with the KiCad library exception). Per-file provenance has not been audited, so check before reusing them elsewhere.
- **Part numbers and vendor references** in `fab/BOM_sg4_revE.csv` are factual references to third-party components. Product names and trademarks (Raspberry Pi, RP2040, Texas Instruments, SparkFun Qwiic, LCSC, and others) belong to their respective owners.
- **`firmware/pico_sdk_import.cmake`** is the standard Raspberry Pi `pico-sdk` import helper (BSD-3-Clause, Copyright (c) 2020 Raspberry Pi (Trading) Ltd.).
