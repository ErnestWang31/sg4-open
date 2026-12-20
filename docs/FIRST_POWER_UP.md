# First power-up and flashing

Run these checks on a freshly assembled **bare board** before connecting any strain gauges or a microSD card.

Equipment needed: multimeter, USB-C data cable, a computer with Chrome or Edge, and a built `sg4-firmware.uf2` (see [`firmware/README.md`](../firmware/README.md)). An oscilloscope is recommended on board 1 to check USB hot-plug behavior.

Test pads along the top edge of the board: `5V`, `3V3`, `3VA`, `2V5`, `GND`. Debug pads near U1: `CLK`, `DIO`, `RUN`.

## 1. Visual inspection and continuity check

1. Inspect under magnification: USB-C (`J1`), RP2040 (`U1`, 0.4 mm pitch QFN), ADS131M08 (`U6`, 0.5 mm TQFP), TPS259533 eFuse (`U9`), and microSD (`J12`).
   - `J10` (`TRIG/IO`), `J13` (`AUX`), and their associated passives/ESD are intentionally unpopulated in the default BOM.
2. With USB unplugged, measure resistance from each rail test pad (`5V`, `3V3`, `3VA`, `2V5`) to `GND` in both probe polarities. Expect no dead shorts (more than a few hundred ohms once bypass capacitors charge).

## 2. First USB power-up and rail checks

1. Plug in a USB-C cable (if available, use a current-limited 5 V USB power meter or bench supply at 150 mA limit for the very first plug-in).
   - `PWR` LED (`D2`) should light.
   - Blank flash on a new RP2040 automatically enumerates as a USB mass-storage drive named `RPI-RP2`.
2. Measure the test pads referenced to `GND`:
   - `5V`: ~4.75–5.25 V (downstream of `U9` OVP eFuse)
   - `3V3`: ~3.27–3.54 V (nominal ~3.40 V)
   - `3VA`: ~3.27–3.54 V (nominal ~3.40 V)
   - `2V5`: ~0 V (bridge excitation is off at boot until enabled by the host)
   - If any rail is out of range or draws excessive current, unplug immediately and inspect for bridges.
3. *(Optional, board 1 bench check)* If you have an oscilloscope, probe `5V` during a USB hot-plug to verify the overshoot behind `U9` stays below the 6.0 V absolute maximum of `U2`–`U4`.

## 3. Flash the firmware

1. If the `RPI-RP2` drive is not already mounted, unplug USB, hold `BOOT` (`SW1`), plug in USB-C, and release `BOOT`.
2. Copy `sg4-firmware.uf2` onto the `RPI-RP2` drive.
3. The drive unmounts and the board reboots. The `STAT` LED (`D3`) should blink slowly (1 Hz, idle), and `EXC` (`D8`) stays off.
4. Press `RESET` (`SW2`) briefly to confirm the board resets cleanly back to slow blink.

## 4. Verify communication and excitation

1. Open [`web/sg4-logger.html`](../web/sg4-logger.html) in Chrome or Edge.
2. Click **Connect** and select the SG4 serial port.
3. Open the **Board messages** panel and check the status line:
   - `adc=ok` with a valid ADS131M08 ID (`0x28xx`)
   - `fault=none`
   - `meas_mhz` agrees with `rate_mhz` once streaming starts
4. Turn **Excitation** on. The `EXC` LED (`D8`) lights, and test pad `2V5` should read ~1.204 V (`exc_sel 0`, safe boot default), matching the bridge voltage shown in the logger.
5. Switch to 2.528 V (`exc_sel 1`) and verify `2V5` reads ~2.528 V, then turn excitation off.
   - Check common-mode margin before using high gains at 2.528 V: `(3VA - 1.8 V) - (2V5 / 2)` should be at least 0.05 V. If lower, use 1.204 V mode (`exc_sel 0`).

## 5. Next step: wire gauges

Unplug USB before wiring gauges or inserting a microSD card. Continue with [`USER_GUIDE.md`](USER_GUIDE.md).
