# SG4 firmware interface

This file is the contract between the SG4 board, its firmware and the browser logger page.

## Hardware summary

| Item | Value |
| --- | --- |
| Microcontroller | RP2040, 12 MHz crystal (ABM8-272-T3), GD25Q16ESIGR flash (boot2: w25q080) |
| Converter | ADS131M08IPBSR, 8-channel simultaneous 24-bit delta-sigma, internal 1.2 V reference |
| Converter clock | From the RP2040, GPIO21 clock output. No separate oscillator. |
| Excitation | Selectable 1.204 V / 2.528 V (SGM2019-ADJ + AO3400A), switched by EXC_EN and selected by EXC_SEL |
| USB | USB-C, full speed, CDC serial (Web Serial in Chrome or Edge) |

## RP2040 pin map (Rev E)

| GPIO | Direction | Net | Function |
| --- | --- | --- | --- |
| 0 | io | EXP_0 | Trigger/sync/encoder header (UART0 TX / PWM0 A / PIO / SIO). |
| 1 | io | EXP_1 | Trigger/sync/encoder header (UART0 RX / PWM0 B / PIO / SIO). |
| 2 | io | EXP_2 | Trigger/sync/encoder header (UART0 CTS / I2C1 SDA / PWM1 A / PIO / SIO). |
| 3 | io | EXP_3 | Trigger/sync/encoder header (UART0 RTS / I2C1 SCL / PWM1 B / PIO / SIO). |
| 4 | io | QWIIC_SDA | I2C0 SDA. Qwiic header. |
| 5 | io | QWIIC_SCL | I2C0 SCL. Qwiic header. |
| 6 | io | EXP_6 | Trigger/sync/encoder header (UART1 CTS / I2C1 SDA / PWM3 A / PIO / SIO). |
| 7 | io | EXP_7 | Trigger/sync/encoder header (UART1 RTS / I2C1 SCL / PWM3 B / PIO / SIO). |
| 8 | io | EXP_8 | Trigger/sync/encoder header (UART1 TX / PWM4 A / PIO / SIO). |
| 9 | io | EXP_9 | Trigger/sync/encoder header (UART1 RX / PWM4 B / PIO / SIO). |
| 10 | out | SD_SCK | SPI1 SCK. MicroSD slot. |
| 11 | out | SD_MOSI | SPI1 TX. MicroSD slot. |
| 12 | in | SD_MISO | SPI1 RX. MicroSD slot. |
| 13 | out | SD_CS | MicroSD chip select, active low. Drive as a GPIO. |
| 14 | in | SD_CD | MicroSD card detect, active low on insert (internal pull-up). |
| 15 | out | EXC_SEL | Excitation voltage select: 0 = 1.204 V low-power safe default (hardware pulldown R63 and firmware boot default), 1 = 2.528 V normal. |
| 16 | in | ADC_DOUT | SPI0 RX. Converter data out. |
| 17 | out | ADC_CS | Chip select, active low. Drive as a GPIO. |
| 18 | out | ADC_SCLK | SPI0 SCK. SPI mode 1 (CPOL 0, CPHA 1). |
| 19 | out | ADC_DIN | SPI0 TX. Converter data in. |
| 20 | in | ADC_DRDY | Data ready, active low, falling edge for each new sample set. |
| 21 | out | ADC_CLK | Master clock to XTAL1/CLKIN through 33 ohm. Use clock output GPOUT0. |
| 22 | out | ADC_RST | SYNC/RESET, active low. Low at boot (pad pull-down). |
| 23 | out | EXC_EN | High turns on bridge excitation. Low at boot. |
| 24 | out | SHUNT_EN | High connects a 100 kohm 0.1 % shunt from S+ to EX- on all four channels. |
| 25 | out | LED | Status LED, active high. |
| 26 | out | HB_EN1 | High connects channel 1 S- to the on-board half-bridge midpoint. |
| 27 | out | HB_EN2 | Same for channel 2. |
| 28 | out | HB_EN3 | Same for channel 3. |
| 29 | out | HB_EN4 | Same for channel 4. |

BOOTSEL is a push button on QSPI_SS. Rev E adds a hardware reset push button on `RUN` (no GPIO used) and an excitation indicator LED (`D8`) driven from `EXC_EN` (GPIO23).

## Converter clock

Set the system PLL to 1572 MHz VCO, post dividers 6 and 2, for a 131 MHz system clock.
Output the system clock divided by 16 on GPIO21. This is an integer divide with 50 % duty cycle.
The converter clock is then 8.1875 MHz, inside the 8.2 MHz limit for gains above 2.
The SPI clock comes from the same system clock, so SPI stays synchronous with the converter clock (datasheet section 8.3.5).
Output data rate = clock / 2 / OSR. The rates are 0.055 % below the round values. The firmware reports the exact rate.

## Converter channel map

| Converter channel | Input | Default gain | Use |
| --- | --- | --- | --- |
| CH0 | AIN0P = CH1 S+ , AIN0N = CH1 S- | 32 | Strain channel 1 |
| CH1 | AIN1P = CH2 S+ , AIN1N = CH2 S- | 32 | Strain channel 2 |
| CH2 | AIN2P = CH3 S+ , AIN2N = CH3 S- | 32 | Strain channel 3 |
| CH3 | AIN3P = CH4 S+ , AIN3N = CH4 S- | 32 | Strain channel 4 |
| CH4 | AIN4P = EX+ x 100/2100, AIN4N = AGND | 8 | Excitation monitor |
| CH5 to CH7 | Rev E auxiliary analog inputs | 1 | Disabled by default (`proto=1` 5-channel mode); enable with `aux 1`. |

Excitation voltage = CH4 voltage x 21. The firmware or the page must divide each bridge voltage by the measured excitation voltage.
All results are then ratiometric (mV/V) and do not depend on the regulator accuracy.

## Bridge configurations

| Configuration | Wiring at the 6-way terminal | HB_ENn |
| --- | --- | --- |
| Quarter bridge, 3-wire, 120 ohm | Gauge wire A to EX+. The two wires from the other gauge tab go to S+ and Q120. | High |
| Quarter bridge, 3-wire, 350 ohm | Same, with Q350 in place of Q120. | High |
| Half bridge | Gauge 1 from EX+ to S+. Gauge 2 from S+ to EX-. | High |
| Full bridge or load cell | EX+, EX-, S+, S-. | Low |

Q120 and Q350 are precision completion resistors from the terminal to EX- (AGND).
The half-bridge midpoint is a 1 kohm + 1 kohm 0.1 % divider from EX+ to EX- on each channel.

## Shunt calibration

SHUNT_EN high puts 100 kohm 0.1 % in parallel with the lower arm (S+ to EX-).
The expected step in bridge ratio comes from the resistor values only.
The page compares the measured step with the expected step to verify the wiring and the gain.

## Required behavior

1. Start-up: set the clocks, start GPIO21 clock, wait, release ADC_RST, read the ID register, write and verify the configuration.
2. Keep EXC_EN low until the host connects and enables excitation. Turn it off if the monitor reads below the fault threshold for 100 ms (2.0 V when `EXC_SEL = 1`, 0.95 V when `EXC_SEL = 0`), and report the fault.
3. Read every sample set on the DRDY falling edge. Check the frame CRC. Count the CRC errors and the missed samples.
4. Stream the samples over USB CDC with a sequence counter, so the page can detect lost data.
5. Accept commands: sample rate (OSR), gain for each channel, bridge configuration for each channel, excitation on or off, shunt on or off, start, stop, status, reboot to the USB bootloader.
6. LED: slow blink when idle, solid when streaming, fast blink on a fault.

## Wire protocol

This section describes firmware 1.1.0 (`firmware/`) and the logger page (`web/sg4-logger.html`).
The board is a USB CDC serial port. USB VID 0x2E8A, PID 0x000A (the pico-sdk defaults). The baud rate setting has no effect.
The host should set DTR when it opens the port. When DTR drops or USB goes away, the board stops streaming and switches the excitation and the shunt off.

### Host to board: command lines

One ASCII line for each command, ended by LF or CR. Not case sensitive. At most 63 characters.
Channel numbers are 1 to 4, as printed at the terminals. Channel n is converter channel n-1.

| Command | Meaning | Reply |
| --- | --- | --- |
| `ver` | Firmware and protocol version | `ver sg4 fw=1.1.0 proto=1` |
| `status` or `?` | Status line, see below | `st ...` |
| `start` | Start sending data packets | `ok start` |
| `stop` | Stop sending data packets | `ok stop` |
| `osr N` | Oversampling ratio. N = 512, 1024, 2048, 4096, 8192 or 16384. Default 4096. | `ok osr 4096` |
| `gain C G` | Gain of channel C. G = 8, 16, 32, 64 or 128. Default 32. | `ok gain 1 32` |
| `bridge C T` | Bridge type of channel C. T = `full` (HB_EN low), `half` or `quarter` (HB_EN high). Default `full`. | `ok bridge 2 quarter` |
| `exc on` / `exc off` | Bridge excitation. `exc on` also clears an excitation fault. | `ok exc on` |
| `exc_sel 0` / `exc_sel 1` | Select excitation voltage: `0` = 1.204 V low-power safe default (0.95 V fault limit, boot default matching R63), `1` = 2.528 V normal (2.0 V fault limit). | `ok exc_sel 1` |
| `aux 0` / `aux 1` | Enable or disable ADS131M08 auxiliary channels CH5 to CH7 in `CLOCK` (`0` = CH0..CH4, `1` = CH0..CH7). Default `0` (`proto=1`). | `ok aux 1` |
| `shunt on` / `shunt off` | 100 kohm shunt on all four channels | `ok shunt on` |
| `clear` | Clear the error counters and the excitation fault. Try the converter again after a converter fault. | `ok clear` |
| `boot` | Restart into the USB boot loader (RPI-RP2 drive) for a firmware update | `ok boot` |

A bad command gives `err <reason>`. A command that needs the converter gives `err converter fault: <reason>` when the converter does not work.

`osr` and `gain` stop the capture for a few milliseconds, write the converter registers, read them back and start again.
Samples taken with the old setting and the first 4 unsettled samples are dropped. The next data packet has the RESTART flag.

Sample rate = 4093750 Hz / OSR:

| OSR | 512 | 1024 | 2048 | 4096 | 8192 | 16384 |
| --- | --- | --- | --- | --- | --- | --- |
| Rate (per second) | 7995.605 | 3997.803 | 1998.901 | 999.451 | 499.725 | 249.863 |

Example session:

```
> ver
< ver sg4 fw=1.1.0 proto=1
> osr 4096
< ok osr 4096
> gain 1 64
< ok gain 1 64
> bridge 1 quarter
< ok bridge 1 quarter
> exc on
< ok exc on
> start
< ok start
< (data packets)
```

### Board to host: packets

Everything the board sends is a packet. All multi-byte fields are little-endian.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | 0xA5 |
| 1 | 1 | 0x5A |
| 2 | 1 | Type: 0x01 data, 0x02 text |
| 3 | 2 | Payload length N |
| 5 | N | Payload |
| 5+N | 2 | CRC-16 over bytes 2 to 4+N |

The CRC is the same as the converter uses: CCITT polynomial 0x1021, start value 0xFFFF, most significant bit first, no final XOR (ADS131M08 datasheet section 8.3.12).
Check value: the ASCII text `123456789` gives 0x29B1.
A receiver looks for 0xA5 0x5A, checks the type and the length (at most 1024), then checks the CRC. If the CRC is wrong it moves on by one byte and looks again.

Text packet: the payload is one ASCII line with no line ending (at most 400 characters).
The line starts with `ok`, `err`, `ver`, `st` (status) or `ev` (event).

Data packet payload:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 4 | `seq`: sequence number of the first sample set in the packet |
| 4 | 1 | `flags`, see below |
| 5 | 2 | `gains`: 3 bits for each channel, CH0 in bits 2:0, CH1 in 5:3, CH2 in 8:6, CH3 in 11:9, CH4 in 14:12. Gain = 2^code. |
| 7 | 1 | `osr_code`: OSR = 128 x 2^code (2 = 512 ... 7 = 16384) |
| 8 | 1 | `nsamp`: number of sample sets, 1 to 16 |
| 9 | 1 | `nch`: codes in each sample set, always 5 |
| 10 | nsamp x 15 | Sample sets. Each has 5 signed 24-bit codes, low byte first: CH0, CH1, CH2, CH3 (strain channels 1 to 4), CH4 (excitation monitor). |

Flags:

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | EXC_ON | Excitation is on |
| 1 | SHUNT_ON | Shunt resistors are connected |
| 2 | EXC_FAULT | The board switched the excitation off after a fault |
| 3 | ADC_FAULT | Converter fault |
| 4 | RESTART | First packet after `start` or after a settings change. A jump in `seq` before this packet is intended. |

A packet is self-contained: it carries the gains and the OSR that belong to its samples.
All sample sets in one packet are consecutive. The largest data packet is 257 bytes.
At 8 kSPS the stream is about 128 kB/s.

### Sequence counter and time

`seq` counts sample sets made by the converter, including the ones that did not reach the host.
The time of a sample is `(seq - seq of the first sample) x OSR / 4093750` seconds.
If `seq` of a packet is not the `seq` of the packet before plus its `nsamp`, sample sets are missing.
Without the RESTART flag this is a loss and the page reports it. The time axis stays correct.

### Scaling

```
V_in   = code x 1.2 V / (gain x 2^23)          (ADS131M08 datasheet, Equation 10)
V_exc  = V_in(CH4) x 21                         (monitor divider 100/2100, CH4 gain 8)
ratio  = V_in(strain channel) / V_exc           (V/V; x 1000 = mV/V)
Vr     = ratio - ratio at zero (tare)
```

The codes 0x7FFFFF and 0x800000 are full scale. The page warns when a code is beyond 98 % of full scale.
The ratio uses the excitation voltage measured in the same sample set, so the result does not depend on the regulator.

Strain from Vr (GF = gauge factor). Positive strain is tension in gauge 1. Gauge 1 is the gauge between EX+ and S+:

| Bridge type | Wiring | Equation |
| --- | --- | --- |
| Quarter | Gauge 1 from EX+ to S+, completion resistor from S+ to EX- | strain = -4 Vr / (GF (1 + 2 Vr)) |
| Half | Gauge 1 from EX+ to S+, gauge 2 from S+ to EX- with the opposite strain | strain = -2 Vr / GF |
| Full | Gauges EX+ to S+ and S- to EX- in tension, the other two in compression | strain = -Vr / GF |
| mV/V only | Load cell on EX+, EX-, S+, S- | value = 1000 x Vr, no sign change |

Source: National Instruments, "SCC-SG Series Strain Gage Modules User Guide" (371073B), section "Strain Equations"
(quarter-bridge type I, half-bridge type II, full-bridge type I). The same equations are in the NI paper "Measuring Strain with Strain Gages".
The lead wire term (1 + RL/RG) of that source is not applied.
The sign was checked against the SG4 circuit: more resistance in gauge 1 pulls S+ down, Vr becomes negative, the strain becomes positive.

Shunt calibration. The shunt Rs = 100 kohm is in parallel with the arm from S+ to EX- (nominal resistance Rg):

```
expected step of the ratio = Rs / (Rg + 2 Rs) - 1/2 = -Rg / (4 Rs + 2 Rg)
Rg = 120 ohm: -0.29982 mV/V        Rg = 350 ohm: -0.87347 mV/V
```

This is the value U in the NI guide named above. The method is described in Micro-Measurements Tech Note TN-514, "Shunt Calibration of Strain Gage Instrumentation".
Read as quarter-bridge strain, the step is Rg / (GF x Rs): +600 microstrain for 120 ohm and +1750 microstrain for 350 ohm at GF 2.
The page measures the ratio with the shunt off, on, and off again (1 s each, after 0.4 s of settling) and compares the step with the expected value. Within 5 % is a pass.

### Status line

Reply to `status`. One text packet, `st` followed by `key=value` pairs:

```
st fw=1.1.0 adc=ok id=0x2840 run=1 exc=1 exc_sel=0 aux=0 shunt=0 fault=none osr=4096 fmod=4093750 rate_mhz=999451 meas_mhz=999451 gain=32,32,32,32 bridge=quarter,half,full,full exc_mv=1204 seq=123456 crc=0 missed=0 overrun=0 usbdrop=0 resets=0 txdrop=0
```

When `aux=1`, the status line appends the latest auxiliary channel readings `aux5=... aux6=... aux7=...`:

```
st fw=1.1.0 adc=ok id=0x2840 run=1 exc=1 exc_sel=1 aux=1 shunt=0 fault=none osr=4096 fmod=4093750 rate_mhz=999451 meas_mhz=999451 gain=32,32,32,32 bridge=quarter,half,full,full exc_mv=2528 aux5=0 aux6=0 aux7=0 seq=123456 crc=0 missed=0 overrun=0 usbdrop=0 resets=0 txdrop=0
```

| Key | Meaning |
| --- | --- |
| `fw` | Firmware version |
| `adc` | `ok`, or the reason of a converter fault: `no_drdy` (no data-ready signal after reset), `bad_id` (ID register is not 0x28xx), `verify` (a register did not read back), `silent` (no data-ready for 200 ms), `clock` (system clock is not 131 MHz) |
| `id` | Converter ID register |
| `run` | 1 while streaming |
| `exc`, `shunt` | 1 when on |
| `exc_sel` | Excitation voltage select: 0 = 1.204 V (boot default), 1 = 2.528 V |
| `aux` | Auxiliary ADC channels CH5..CH7 enabled in `CLOCK` (1 when on); appends `aux5=... aux6=... aux7=...` when `aux=1` |
| `fault` | `none`, `exc_short` or `adc` |
| `osr`, `fmod` | Exact sample rate = fmod / osr in Hz |
| `rate_mhz` | The same rate in millihertz, rounded |
| `meas_mhz` | Rate measured by the board from the data-ready edges and its timer, in millihertz. 0 until 200 samples are in. It must agree with `rate_mhz`. |
| `gain` | Gains of channels 1 to 4 |
| `bridge` | Bridge setting of channels 1 to 4 |
| `exc_mv` | Excitation voltage from the latest monitor sample, in millivolts |
| `seq` | Next sequence number |
| `crc` | Converter frames with a wrong CRC. They are dropped. |
| `missed` | Sample sets the converter made but the board could not read |
| `overrun` | Sample sets dropped because the 1024-frame buffer was full (host too slow) |
| `usbdrop` | Sample sets dropped at `stop` or at a settings change because the USB buffer was full |
| `resets` | Unexpected converter resets. The board sets the converter up again. |
| `txdrop` | Text packets that could not be sent |

Every lost sample set is counted in one of `crc`, `missed`, `overrun` or `usbdrop`, and shows as a jump in `seq`.

### Events and faults

| Event | Meaning |
| --- | --- |
| `ev exc_fault short` | The excitation monitor read below the active fault threshold for 100 ms (0.95 V when `exc_sel=0`, 2.0 V when `exc_sel=1`). EXC_EN and SHUNT_EN are low now. Send `exc on` to try again. |
| `ev adc_fault <reason>` | Converter fault. Excitation off, streaming stopped. Send `clear` to try the converter again. |
| `ev adc_reset recovered` | The converter reset itself. The board set it up again. |

The excitation monitor runs in the interrupt that reads the converter. It does not depend on USB or on the main loop.
It works whenever the excitation is on, also when the board is not streaming.

LED: slow blink (1 Hz) = idle, solid = streaming, fast blink (5 Hz) = fault.

### Converter settings used by the firmware

Datasheet: TI ADS131M08, SBAS950B.

| Register | Value | Meaning |
| --- | --- | --- |
| MODE (02h) | 0110h | 24-bit words, CCITT CRC, SPI timeout on, reset flag cleared, DRDY low until read |
| CLOCK (03h) | 1F80h + OSR code x 4 + 2 (`aux=0`), FF80h + OSR code x 4 + 2 (`aux=1`) | CH0 to CH4 on (`1F80h`, default) or CH0 to CH7 on (`FF80h` when `aux=1`), crystal oscillator off, high-resolution mode. 1F96h (`aux=0`) or FF96h (`aux=1`) at OSR 4096. |
| GAIN1 (04h) | 5555h at gain 32 | Gains of CH0 to CH3 |
| GAIN2 (05h) | 0003h | CH4 gain 8 |
| CFG (06h), THRSHLD_LSB (08h) | reset values | Global chop off, DC block filter off |

Start-up: clock on GPIO21, SYNC/RESET low for 5 ms with the clock running (minimum 2048 clock periods = 250 us), high, 1 ms wait (minimum 5 us), wait for a data-ready edge, read the ID, write and verify the registers.
SPI clock: 8.1875 MHz (system clock / 16). One frame is ten 24-bit words: status, CH0 to CH7, CRC.
