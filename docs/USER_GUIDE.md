# SG4 user guide

SG4 is a 4-channel strain gauge interface. It plugs into a USB port.
A page in the browser shows the strain and saves it to a file.

## Caution

- The gauge terminals are for gauges and load cells only.
- Never connect a voltage to a gauge terminal. No battery. No power supply. No signal from another device.
- An outside voltage can destroy the board.
- Do not let bare gauge wires touch each other or touch metal parts.
- Unplug the USB cable before you change the wiring.
- Do not hot-plug a microSD card while the board is powered. Unplug the USB cable before inserting or removing a microSD card.

## What you need

- The SG4 board and a USB-C cable.
- A computer with Chrome or Edge. Phones and tablets do not work.
- The file `web/sg4-logger.html`.
- Strain gauges of 120 ohm or 350 ohm, or a load cell. A 1 kohm gauge needs one more resistor (see Wiring).
- Lead wire of 24 AWG to 18 AWG. The terminals do not hold thinner wire.

## The terminals

Each channel has a 6-way terminal:

| Terminal | Meaning |
| --- | --- |
| EX+ | Bridge voltage, plus side (1.204 V boot default or 2.528 V) |
| S+ | Signal plus |
| Q120 | Built-in 120 ohm resistor for one 120 ohm gauge |
| Q350 | Built-in 350 ohm resistor for one 350 ohm gauge |
| S- | Signal minus |
| EX- | Bridge voltage, minus side (ground) |

The table follows the board. From left to right the six positions are EX+, S+, Q120, Q350, S-, EX-.

## Wiring

The back of the board has a short wiring table. It shows the terminals for each case below.

### Wire size

- The KF350-3.5-3P screw terminals hold wire from 24 AWG to 18 AWG.
- The leads on a strain gauge are much thinner. A thin lead in the terminal can come loose and give noisy data.
- Solder each gauge lead to a 24 AWG lead wire near the gauge. Then put the lead wire in the terminal.
- As an alternative, crimp a wire ferrule on each thin lead.
- Pull each wire lightly after you tighten the screw. It must not move.

### Keep wires inside their own channel

- Put one wire in each terminal, straight in from the board edge. If a node needs two wires (S+ in the half bridge), join them with a splice or a twin ferrule outside the board.
- Strip 6 mm and use insulated ferrules where you can. No bare copper may show outside a terminal.
- Never lay a wire, a bare lead or a resistor leg across the terminals of another position or another channel. Do not use a loose jumper between terminals. An insulated wire may pass over other terminals only when it is fully insulated up to the terminal.
- Cut each wire to length. Pull the wires of one channel together, 20 mm from the terminals, and tie them (or use the board's strain-relief slots). Then lead the bundle away from the board edge.
- A position that the case below leaves empty stays empty, with its screw closed.

### One gauge (quarter bridge)

Use three wires. Two wires go to one solder tab of the gauge. One wire goes to the other tab.

1. Connect the single wire to EX+.
2. Connect one wire of the pair to S+.
3. Connect the other wire of the pair to Q120 for a 120 ohm gauge. Q120 is next to S+.
   For a 350 ohm gauge use Q350 instead. Q350 is two positions from S+ (Q120 lies between them). Put the Q350 wire straight into the Q350 terminal. It must not pass bare over the empty Q120 terminal. Use a ferrule on that wire.
4. Leave S- and EX- empty.
5. On the page choose "Quarter bridge". Choose the gauge ohms, 120 or 350.

Keep the three wires the same length. Keep them short.

For a 1 kohm gauge the board has no completion resistor. Do this:

1. Connect the gauge between EX+ and S+.
2. Connect a 1 kohm resistor of 0.1 % tolerance between S+ and EX-. Solder an insulated wire to each resistor leg and cover the joints. Put the wires in the S+ and EX- terminals (S+ shares its terminal with the gauge wire: splice them). The resistor stays outside, not over the terminals.
3. Leave Q120, Q350 and S- empty.
4. On the page choose "Quarter bridge" and gauge ohms 1000.

### Two gauges (half bridge)

The two gauges must see opposite strain. One gauge is stretched when the other is squeezed. Top and bottom of a bending beam is a good example.

1. Connect gauge 1 between EX+ and S+.
2. Connect gauge 2 between S+ and EX-. The two S+ wires share one terminal: splice them (or use a twin ferrule) so that one wire enters S+. The EX- wire goes straight into the last position and does not pass over the empty ones.
3. Leave S-, Q120 and Q350 empty.
4. On the page choose "Half bridge". Choose the gauge ohms.

### Four gauges or a load cell (full bridge)

1. Connect the four bridge wires to EX+, EX-, S+ and S-.
2. Leave Q120 and Q350 empty.
3. On the page choose "Full bridge" for four strain gauges. The reading is in microstrain.
4. Choose "mV/V only" for a load cell. The reading is in mV/V.
5. Choose the ohms of one bridge arm, 120 or 350. Most load cells are 350 ohm.

### The sign of the reading

Gauge 1 is the gauge between EX+ and S+.
A positive reading means gauge 1 is stretched (tension).
A negative reading means gauge 1 is squeezed (compression).
"mV/V only" shows S+ minus S- divided by the bridge voltage. A load cell data sheet tells you which way is positive.

## Loading the firmware

You do this once, or when there is new firmware. First build `sg4-firmware.uf2` (see [`firmware/README.md`](../firmware/README.md)).

1. Unplug the board.
2. Hold the BOOT button.
3. Plug in the USB cable while you hold the button.
4. Let go of the button.
5. A drive named RPI-RP2 appears on the computer.
6. Drag the built `sg4-firmware.uf2` onto that drive.
7. The drive goes away. The STAT LED starts to blink slowly. The board is ready.

## First power-up

1. Wire your gauges first. Then plug in the USB cable.
2. The STAT LED blinks slowly, once each second. This means the board is idle.
3. The STAT LED is steady while the page reads data.
4. The STAT LED blinks fast when there is a fault. The page tells you what is wrong.

The bridge voltage stays off until you switch it on from the page.

## Opening the page

1. Open `web/sg4-logger.html` in Chrome or Edge. A double click on the file is enough. No internet is needed.
2. Press Connect.
3. A list appears. Pick the entry "SG4 Strain Gauge Interface". Press Connect in the list.
4. Press the Excitation button. It shows "Excitation: on". On Rev E, the board boots at the safe 1.204 V default (`exc_sel 0`). Select 2.528 V (`exc_sel 1`) for gauges on metal parts.
5. The plot starts to move.

If the page says the browser cannot use serial ports, you are not in Chrome or Edge on a computer.

You can press Demo mode to try the page with no board. The data is made up.

## Settings for each channel

- On: untick a channel you do not use.
- Name: any name you like. It is used in the file.
- Bridge type: must match your wiring.
- Gauge factor: printed on the gauge packet. It is often near 2.0.
- Gauge ohms: 120, 350 or 1000.
- Gain: 32 is a good start. Use a lower gain if the page says the input is out of range. Use a higher gain for very small signals.

Sample rate: 1000 per second is a good start. Use a lower rate for slow signals. The noise is lower then.

## Zero

1. Take the load off the part.
2. Wait a second.
3. Press Zero for one channel, or Zero all.

The reading now starts at zero. Zero uses the mean of the last second.

## Check wiring

Do this once after you wire a gauge.

1. Switch the excitation on.
2. Keep the part still.
3. Press Check wiring. It takes about five seconds.
4. The board connects a 100 kilohm test resistor in each channel. The reading must jump by a known amount.
5. Read the table. "Good" means the wiring and the settings are right. The difference is then within 5 %.

If a channel is not good:

- "No step": the gauge is not connected to S+. Check the screws.
- "Wrong sign": S+ and S- are swapped.
- "The step is wrong": the gauge ohms setting or the bridge type does not match the gauge.
- "Input out of range": a wire is open or on the wrong terminal.
- "The reading moved": the part was not still. Try again.

## Recording

1. Press Record.
2. Choose where to save the file.
3. Do your test.
4. Press Stop.

The file is a CSV file. A spreadsheet can open it.
It holds every sample, not only the points on the plot.
The columns are: time in seconds, then for each channel the strain in microstrain and the raw signal in mV/V, then the bridge voltage.
A channel set to "mV/V only" has the zeroed mV/V value in place of the strain.
Do not change the sample rate while you record.

## Messages

| Message | What to do |
| --- | --- |
| Not connected | Press Connect and pick the SG4 port. |
| The excitation is off | Press the Excitation button. |
| Excitation fault | A gauge wire is shorted. The board switched the bridge voltage off. Unplug, fix the wiring, plug in, switch the excitation on. |
| The input is out of range | The gauge is open, not connected, or on the wrong terminals. If the wiring is right, pick a lower gain. |
| Samples were lost | The computer was too slow. Pick a lower sample rate. Close other programs. Use a short, good USB cable. |
| The measuring chip does not answer | Unplug the board and plug it in again. |
| The board is gone | Check the USB cable. Press Connect again. |

## Good habits

- Let the board and the gauges warm up for a few minutes before you press Zero.
- Keep gauge wires short and away from motors and power cables.
- Press Zero again after you change the wiring or the bridge type.

## The part material

- Rev E provides selectable bridge excitation: 1.204 V (`exc_sel 0`, safe boot default) and 2.528 V (`exc_sel 1`).
- Keep 1.204 V (`exc_sel 0`) for gauges on plastic and composite parts. Plastic does not carry heat away well, and 1.204 V cuts gauge self-heating by about 4x compared to 2.528 V ([Micro-Measurements TN-502](https://intertechnology.com/Vishay/pdfs/TechNotes_TechTips/TN-502.pdf)).
- Select 2.528 V (`exc_sel 1`) for gauges on metal parts such as steel and aluminum. A 120 ohm gauge takes about 13 mW at 2.528 V, which metal carries away easily.

## Small gauges

- A gauge with a very small grid (about 1 mm or less) has less area to lose heat.
- Keep the safe 1.204 V boot default (`exc_sel 0`) for small grids, slow or steady readings, and gauges on thin sheet metal to reduce warm-up drift.
- At 2.528 V (`exc_sel 1`), a 350 ohm gauge takes about 4.5 mW. For vibration and motion on thick steel or aluminum, this is in the range that [Micro-Measurements TN-502](https://intertechnology.com/Vishay/pdfs/TechNotes_TechTips/TN-502.pdf) recommends.
- Switch the excitation on and wait until the reading is steady. Then press Zero.

## Static electricity

- The S+, S-, Q120 and Q350 terminals have protection diodes against static discharge.
- Touch the metal shell of the USB connector before you touch the gauge wires.

## Test pads

| Pad name on the board | What you measure |
| --- | --- |
| 5V | USB supply after the OVP eFuse, about 5 V |
| 3V3 | Digital supply, ~3.40 V |
| 3VA | Analog supply, ~3.40 V |
| 2V5 | Bridge voltage, 1.204 V (`exc_sel 0`, boot default) or 2.528 V (`exc_sel 1`) when the excitation is on |
| GND | Ground. Put the black probe here. |
| CLK, DIO, RUN | Debug probe pads. You do not need them in normal use. |
