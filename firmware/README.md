# SG4 firmware

Firmware for the SG4 Rev E 4-channel USB strain gauge interface (RP2040 + ADS131M08).
The hardware/software contract is [`docs/FIRMWARE_INTERFACE.md`](../docs/FIRMWARE_INTERFACE.md) (pin map, clock plan, required behavior, and wire protocol).

> **Note:** A prebuilt `.uf2` binary is not checked into this repository. Build `sg4-firmware.uf2` from source below, then load it by holding `BOOT`, plugging in USB-C, and copying the `.uf2` file to the `RPI-RP2` drive.

## Files

| File | Content |
| --- | --- |
| `boards/sg4.h` | `pico-sdk` board header: 12 MHz crystal (ABM8-272-T3), 2 MB GD25Q16E flash (`boot2_w25q080`), 131 MHz system clock |
| `src/sg4_pins.h` | Rev E RP2040 pin map |
| `src/ads131m08.h` | ADS131M08 registers, commands, and timing (each constant cites its datasheet section) |
| `src/sg4_logic.c/.h` | Pure logic, also compiles on a host PC: CRC-16, converter frames, register values, USB packets, command parser, excitation monitor |
| `src/adc_hw.c/.h` | Clock output (`GPIO21`), reset, SPI0, DMA, DRDY interrupt, 1024-frame ring buffer |
| `src/main.c` | Main loop: USB CDC, commands, streaming, fault handling, status LED |
| `src/usb_descriptors.c`, `src/tusb_config.h` | USB CDC device (TinyUSB), VID `0x2E8A`, PID `0x000A` |
| `test/` | Host unit tests (C logic + JS logger decoder cross-check) |

## How it works

- Startup code sets the RP2040 system clock to 131 MHz from `boards/sg4.h` (VCO 1572 MHz, post dividers 6 and 2).
- `GPIO21` outputs `sys_clk / 16 = 8.1875 MHz` to the ADS131M08 master clock. SPI0 also runs at `sys_clk / 16` so SPI stays synchronous with the converter clock.
- Each `DRDY` falling edge starts one 30-byte SPI frame via DMA. A short completion interrupt ends the frame, runs the excitation short-circuit monitor, and pushes the frame into a 1024-frame ring buffer.
- The main loop validates the frame CRC, packs up to 16 sample sets into a framed USB packet, and transmits it over USB CDC.
- If the host falls behind, dropped sample sets are counted (`overrun`) while the sequence number (`seq`) continues advancing so the host detects gaps and keeps the time axis accurate.

## Build

Requires `pico-sdk` 2.x (with its TinyUSB submodule), CMake, Ninja, and an Arm GNU Embedded toolchain (`arm-none-eabi-gcc`).

```sh
git clone --depth 1 -b 2.1.1 https://github.com/raspberrypi/pico-sdk.git
git -C pico-sdk submodule update --init --depth 1 lib/tinyusb
export PICO_SDK_PATH=$PWD/pico-sdk
cmake -G Ninja -S firmware -B build -DCMAKE_BUILD_TYPE=Release
ninja -C build
```

The built UF2 image is `build/sg4-firmware.uf2`. (`pico-sdk` downloads and builds `picotool` automatically to package the `.uf2`.)

## Host tests

Run from the `firmware/` directory:

```sh
sh test/run_tests.sh /tmp/sg4-test                 # C tests of src/sg4_logic.c + test vectors
node test/test_js_decoder.js /tmp/sg4-test         # web logger decoder vs firmware encoder
python3 ../web/test/test_demo_page.py              # browser Demo mode (requires Playwright + Chromium)
```

## Not yet verified on physical hardware

The firmware compiles cleanly and passes its host test suite, but has not yet been run on an assembled Rev E board:

- SPI, DMA, and `DRDY` interrupt timing on hardware.
- Converter reset, ID read, and register read-back.
- `SYNC` pulse and restart sequence.
- Full 8 kSPS USB CDC streaming throughput.
- Excitation short-circuit fault shutdown on hardware.
- Output rate at OSR 16384 (compare `rate_mhz` and `meas_mhz` in the `status` reply).
- Firmware guard refusing `exc_sel 1` (2.528 V) at gain 8/16 full-scale (optional future refinement; boot default `exc_sel 0` is safe across all gains).
