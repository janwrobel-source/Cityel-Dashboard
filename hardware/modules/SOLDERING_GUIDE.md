# CityEl Dashboard (Option 3) — Soldering & Assembly Guide

Step-by-step manual assembly, soldering, module preparation, and staged bring-up guide for the **CityEl Dashboard Option 3 Carrier PCB (Rev 2.1)** (`134.5 × 104.0 mm`, 2-layer THT, [`cityel_dashboard_modules.kicad_pcb`](cityel_dashboard_modules.kicad_pcb)).

> **Board Reference Orientation:** Throughout this guide, **"Top"** means the long edge with the row of screw terminals (`J1`, `J3`, `J4`, `J5`) at the top, looking at the **Front (component) side** of the PCB (`J1` at top-left, `J5` at top-right, `J9` at lower-left, `J10` at bottom-left, `J11` at bottom-right, `J8` at middle-right).

---

## 1. Tools & Supplies

- Temperature-controlled soldering iron (330–350 °C for leaded 63/37, 360–375 °C for lead-free) + chisel tip
- Rosin-core solder (0.6–0.8 mm) & flux pen / isopropyl alcohol for cleanup
- Flush wire cutters & needle-nose pliers (for cutting female pin header strips)
- Fine sandpaper or nail file (for smoothing cut header ends)
- Digital multimeter (continuity + DC voltage — **mandatory** for setting `M1` buck voltage before power-up!)
- 12 V DC bench supply (or 12 V battery + 1 A inline fuse) for staged bring-up
- Small flathead screwdriver (for `M1` trimpot & Phoenix Contact screw terminals)

---

## 2. Recommended Soldering Order (Low-to-High Profile)

Always solder from **shortest to tallest** components so parts stay flush against the PCB when flipped upside down.

### Stage 1 — 1/4 W Axial Resistors (21 pcs) *(Non-polarized)*

Bend leads cleanly at 7.62 mm pitch, insert flush, solder, and trim. Double-check resistor values with a multimeter before soldering — especially `R8` (`3.3 kΩ`), `R24` (`4.7 kΩ`), `R31` (`100 Ω`), and `R34` (`100 kΩ`).

| Value | Qty | Reference Designators | Role |
|---|---:|---|---|
| **2.2 kΩ** | 11 | `R11`–`R18`, `R19`–`R20`, `R23` | 12 V optocoupler input current limiters (`J3`, `J4` FAN1/2, `J5` SIF/Hall) |
| **10 kΩ** | 6 | `R5`, `R6`, `R7`, `R21`, `R22`, `R32` | Supercap balance (`R5`/`R6`), 12 V sense divider (`R7`), 36 V HEAT1/2 (`R21`/`R22`), MOSFET gate pulldown (`R32`) |
| **3.3 kΩ** | 1 | `R8` | Bottom leg of 12 V power-loss sense divider (`PWR_LOSS_N`) |
| **4.7 kΩ** | 1 | `R24` | `PC817` (`U4`) collector pull-up to `+3V3` |
| **100 Ω** | 1 | `R31` | MOSFET (`Q1`) gate series resistor |
| **100 kΩ** | 1 | `R34` | `MAX98357A` (`M5`) `GAIN` pulldown to `GND` (sets 15 dB gain) |

---

### Stage 2 — Diodes & Protection (`D1`–`D7`, `F1`, `C10`) *(CHECK POLARITY!)*

> **CRITICAL:** In all diode footprints on this board, the **silver/white cathode band** goes to **Pin 1** (square pad / silkscreen bar). Verify every diode direction below before soldering!

| Ref | Part | Qty | Orientation / Polarity (Front View, `J1`–`J5` at Top) |
|---|---|---:|---|
| `D1` | **1.5KE15A** (DO-201 TVS) | 1 | Horizontal — **Cathode band faces LEFT** (`12V_FUSED` left, `GND` right) |
| `D2` | **1N5822** (DO-201 Schottky) | 1 | Horizontal — **Cathode band faces LEFT** (`12V_PROT` left, `12V_FUSED` right) |
| `D3` | **1N5822** (DO-201 Schottky) | 1 | Horizontal — **Cathode band faces LEFT** (`+5V` left, `+5V_BUCK` right) |
| `D4` | **1N5822** (DO-201 Schottky) | 1 | Horizontal — **Cathode band faces LEFT** (`+5V` left, `SCAP_TOP` right) |
| `D5` | **1N4007** (DO-41 clamp) | 1 | Vertical — **Cathode band faces DOWN** (`+3V3` bottom, `PWR_LOSS_N` top) |
| `D6`, `D7` | **1N4007** (DO-41 blocking) | 2 | Vertical — **Cathode band faces DOWN** (`FAN1`/`FAN2` bottom, `U3` cathode top) |
| `F1` | **PTR030V0185-BK** (1.85 A PTC) | 1 | Non-polarized — radial/axial leads bent to 7.62 mm pitch |
| `C10` | **100 nF 50 V** ceramic cap | 1 | Non-polarized — 5.0 mm pitch (`PWR_LOSS_N` debounce filter) |

---

### Stage 3 — 1 W Power Resistors (3 pcs) *(Non-polarized)*

| Ref | Part | Qty | Pitch / Orientation |
|---|---|---:|---|
| `R4` | **10 Ω 1 W** (`PR01-10R`) | 1 | Horizontal, 12.7 mm pitch — supercap inrush charge limiter |
| `R29`, `R30` | **10 Ω 1 W** (`PR01-10R`) | 2 | Vertical, 12.7 mm pitch — frontlight LED current limiters (`LED1`/`LED2`). Leave ~2 mm air gap off the PCB for cooling. |

---

### Stage 4 — Optocouplers (`U1`–`U4`) *(CHECK PIN-1 NOTCH!)*

| Ref | Part | Package | Pin-1 Orientation (Front View, `J1`–`J5` at Top) |
|---|---|---|---:|
| `U1`, `U2`, `U3` | **LTV-847** (quad opto) | DIP-16 | **Notch / Pin-1 dot faces LEFT** (Pin 1 is bottom-left, Pin 16 is top-left) |
| `U4` | **PC817** (single opto) | DIP-4 | **Pin-1 dot at TOP-LEFT** (Pin 1 = `SIF_OPTO_A` top-left, Pin 2 = `SGND` bottom-left) |

---

### Stage 5 — Female Pin Header Sockets for Modules (`M1`–`M11`)

You have **2× 40-pin** 2.54 mm female header strips (`DS1002-01-1X40V13`). Cutting a female header sacrifices **1 pin position per cut**:
1. Pull the metal contact out of the sacrificial slot with needle-nose pliers.
2. Cut cleanly down the center of that empty plastic slot with flush cutters.
3. Sand the cut edge smooth so adjacent sockets don't interfere.

#### Exact Cutting Map (67 socket slots + 9 sacrificial cuts = 76 of 80 pins used)
- **Strip 1 (40 pins → 38 used + 1 end cut = 39, 1 spare):**
  - `10` (`M3`) + `[cut]` + `10` (`M4`) + `[cut]` + `8` (`M8`) + `[cut]` + `7` (`M5`)
- **Strip 2 (40 pins → 38 used + 1 end cut = 39, 1 spare):**
  - `6` (`M2`) + `[cut]` + `5` (`M9`) + `[cut]` + **`5` (`M11` — pull out pins 2 & 4!)** + `[cut]` + `4` (`M1`) + `[cut]` + `4` (`M6`) + `[cut]` + `4` (`M7`) + `[cut]` + `4` (`M10`)
  - *For `M11` (`5.08 mm` RS485 pitch):* Pull out metal contacts **2** and **4** from the 5-slot piece so the remaining 3 contacts (`1, 3, 5`) drop straight into `M11`'s 3 PCB holes at exact `5.08 mm` spacing and match `M6`'s `8.5 mm` socket height!

#### Soldering Alignment Tip
- Tack **one end pin** of each female socket first, check that it sits perfectly vertical and flat against the PCB, then solder the remaining pins.
- **Especially for multi-header modules (`M3`+`M4`+`M9` `PCF8575`, `M7`+`M10` `ADuM1201`, and `M6`+`M11` `TTL-RS485`):** Tack the sockets lightly, test-fit the module (with loose male headers inserted) to verify zero binding across rows, then finish soldering all socket pins.

---

### Stage 6 — Shrouded 2×10 IDC Header (`J2`) & MOSFET (`Q1`)

| Ref | Part | Orientation (Front View, `J1`–`J5` at Top) |
|---|---|---|
| `J2` | **T821-1-20-S1** (2×10 shrouded IDC) | **Keying notch faces LEFT** (odd pins `1, 3..19` on left: `IO8` top-left → `3V3` bottom-left; matches back silkscreen!) |
| `Q1` | **IRLZ44N** (TO-220 N-MOSFET) | **Metal heatsink tab faces UP** (toward top edge `J4`/`J5`; left-to-right pins: `Gate`, `Drain`, `Source`) |

---

### Stage 7 — 5.08 mm Screw Terminals (`J1`, `J3`, `J4`, `J5`, `J8`, `J9`, `J10`, `J11`)

You have **`8× MKDSN2.5/2-5.08`** (2-pin) and **`5× MKDSN2.5/3-5.08`** (3-pin) = **31 poles total**. Slide the interlocking dovetails together **before** inserting into the PCB:

| Ref | Poles | Interlock Combination | Wire Entry Direction |
|---|---:|---|---|
| `J1` (`12V_IN`) | 2 | `1× 2-pin` | Faces **TOP** (outward edge) |
| `J3` (`HARNESS_12V`) | 8 | `3-pin + 3-pin + 2-pin` | Faces **TOP** (outward edge) |
| `J4` (`FAN_HEAT_IN`) | 5 | `3-pin + 2-pin` | Faces **TOP** (outward edge) |
| `J5` (`SIF_OR_HALL_IN`) | 3 | `1× 3-pin` | Faces **TOP** (outward edge) |
| `J8` (`FRONTLIGHT_2x3V`) | 4 | `2-pin + 2-pin` | Faces **RIGHT** (outward edge) |
| `J9` (`USB_5V_OUT`) | 2 | `1× 2-pin` | Faces **TOP** (or outward as preferred — check wire routing) |
| `J10` (`FARD_UART_ISO`) | 4 | `2-pin + 2-pin` | Faces **BOTTOM** (outward edge) |
| `J11` (`JKBMS_RS485_ISO`) | 3 | `1× 3-pin` | Faces **BOTTOM** (outward edge) |

---

### Stage 8 — Supercapacitors (`C8`, `C9`) *(CHECK POLARITY!)*

- **Part:** 2× `HV1020-2R7505-R` (`5 F 2.7 V`, radial Ø10 × 31.5 mm, 5.0 mm pitch).
- **Polarity (Front View):**
  - `C8`: **`+` (longer lead) LEFT** (`SCAP_TOP`), **`-` (stripe) RIGHT** (`SCAP_MID`)
  - `C9`: **`+` (longer lead) LEFT** (`SCAP_MID`), **`-` (stripe) RIGHT** (`GND`)
- **Enclosure height note:** These capacitors are `31.5 mm` tall when mounted upright. If your 3D-printed enclosure is shallower, you can gently bend their leads 90° so they lie flat over the empty board area — just ensure the exposed leads don't touch nearby pads or mounting hole `MH1`.

---

## 3. Preparing & Installing the 7 Breakout Modules

> **Do NOT plug any module into the carrier PCB until you finish its bench prep below!**

### 1. `M1` — MP1584EN 3 A Buck Converter *(CRITICAL BENCH ADJUSTMENT)*
1. **Before connecting to the carrier PCB**, wire 12 V DC to `IN+` / `IN-` on the MP1584EN and connect a multimeter to `OUT+` / `OUT-`.
2. Turn the tiny brass trimpot slowly until the output reads **`5.20 V`** (`±0.05 V`).
   - *Why `5.20 V`?* Schottky diode `D3` drops `~0.35 V` under load, placing the CrowPanel `+5V` rail at **`~4.85 V`** and charging the two series 2.7 V supercaps to **`2.60 V/cell`** (safely under their `2.70 V` max rating).
3. Put a tiny dab of nail polish or hot glue on the trimpot screw so vehicle vibration cannot drift it.
4. **Mount flat & wire outside the outline:** The `17 × 22 mm` **`MP1584 BUCK`** silkscreen box in the upper-left corner is completely pad-free and via-free, while the 4 connection points **`M1`** (Left → Right: **`1=IN+`**, **`2=IN-`**, **`3=OUT+`**, **`4=OUT-`**, labeled on both front and back silkscreen) sit **outside and directly below** the box:
   - **Option A — Unpluggable 4-pin pigtail (recommended):** Solder the 4-pin female socket into `M1`, solder four short (`~20 mm`) 20–22 AWG insulated wires from a `1×4` male header to the `MP1584EN` corner pads, stick the `MP1584EN` flat onto the empty `MP1584 BUCK` rectangle with double-sided foam tape, and plug the 4-pin connector into `M1`.
   - **Option B — Direct wire solder (lowest profile):** Leave the `M1` female socket off during Stage 5, foam-tape the `MP1584EN` flat inside the `MP1584 BUCK` box, and solder four short 20–22 AWG wires directly from the `MP1584EN` corner pads into the four `M1` through-holes below it (double-check `IN+`/`OUT+` polarity before powering up!).

### 2. `M2` — DS3231 (ZS-042) I2C RTC *(CR2032 MODIFICATION)*
1. **If using a standard non-rechargeable CR2032 coin cell:** Desolder and remove either the tiny **orange glass diode** or the adjacent **`201` (`200 Ω`) charging resistor** right next to the `VCC` pin on the ZS-042 board (see [`ds3231_cr2032_mod.jpg`](ds3231_cr2032_mod.jpg)). *(Leave the nearby power LED and `102` resistor alone — or optionally remove the power LED if you want to save ~2 mA.)*
   ![DS3231 ZS-042 CR2032 modification](ds3231_cr2032_mod.jpg)
2. Check pin alignment with `M2` socket (top → bottom): `1=32K`, `2=SQW`, `3=SCL`, `4=SDA`, `5=VCC`, `6=GND`.
   - You can either plug the factory right-angle header directly into `M2` (module sits flat over the `M2 DS3231 ZS-042` outline) or swap it for a straight 1×6 male header if you prefer vertical mounting.
3. Insert a fresh CR2032 battery (observe `+` up).

### 3. `M3` + `M4` + `M9` — Blue PCF8575 16-bit I2C Expander
1. Insert the 3 loose male pin header strips (`1×10`, `1×10`, `1×05`) into the soldered `M3`, `M4`, `M9` female sockets on the carrier PCB.
2. Drop the blue `PCF8575` board onto the pins, verifying silkscreen match:
   - **Top (`M3`, L→R):** `P07..P00, VDD, GND`
   - **Bottom (`M4`, L→R):** `P10..P17, VDD, GND`
   - **Right (`M9`, T→B):** `INT, SCL, SDA, VCC, GND`
3. Solder all 25 pins on the top of the `PCF8575` board while seated in the carrier sockets so the alignment is stress-free.
4. *Back `VCC–VDD` solder jumper:* Both `VCC` and `VDD` are tied to `+3V3` on the carrier PCB, so leaving the jumper open or closed is equally safe (I2C stays strictly at 3.3 V).

### 4. `M5` — MAX98357A I2S Audio Amplifier
1. Solder the 1×7 male header onto the module and verify pin order (top → bottom in `M5`): `1=LRC`, `2=BCLK`, `3=DIN`, `4=GAIN`, `5=SD`, `6=GND`, `7=VIN`.
2. Solder the 2-pin speaker screw terminal to `SPK+` / `SPK-` on the module.
3. Connect an 8 Ω / 4 Ω speaker to `SPK+` / `SPK-` (**never** connect either speaker terminal to vehicle/board `GND`).

### 5. `M6` + `M11` — Isolated TTL-RS485 V1.0 (JK-BMS → `J11`)
1. Insert a `1×4` (`2.54 mm`) male header into **`M6`** (top) and a `1×5`-minus-pins-2-&-4 (`5.08 mm` spacing) male header into **`M11`** (bottom, exact `31.0 mm` centered spacing).
2. Seat the `TTL-RS485 V1.0` board **component-side UP** across both rows, matching the silkscreen pin labels inside the `TTL-RS485 V1` box:
   - **Top row (`M6`, Left → Right):** `GND`, `RX`, `TX`, `VIN (+3V3)`
   - **Bottom row (`M11`, Left → Right):** `SHLD (⏚)`, `B-`, `A+`
3. Solder all 7 pins while seated in `M6`/`M11` so both ends of the module are mechanically anchored against vehicle vibration.
4. Wire the JK-BMS RS485 cable directly into the isolated bottom-right screw terminal **`J11`** (`A+`, `B-`, `SHLD`).

### 6. `M7` + `M10` — ADuM1201 Short Board (FarDriver Isolated UART2 → `J10`)
1. Insert two `1×4` male headers into the soldered **`M7`** (top) and **`M10`** (bottom, `12.70 mm` spacing) female sockets on the carrier PCB.
2. Seat the `ADuM1201` board **component-side UP** across both rows, matching the corner pin labels printed inside the `ADuM1201` silkscreen box:
   - **Top row (`M7`, Left → Right):** `G1 (GND)`, `BI (ESP_TX)`, `AO (ESP_RX)`, `V1 (+3V3)`
   - **Bottom row (`M10`, Left → Right):** `G2 (IGND)`, `BO (FD_RX)`, `AI (FD_TX)`, `V2 (IVCC)`
3. Solder all 8 pins while seated in `M7`/`M10`.
4. Wire the FarDriver controller's 4-pin UART cable directly into the isolated bottom-edge screw terminal **`J10`** (`IGND`, `FD_RX`, `FD_TX`, `IVCC`).

### 7. `M8` — MB85RC256V I2C FRAM (32 KB Odometer)
1. Solder the `1×8` male header onto the FRAM breakout (pins pointing down from the back of the FRAM board so **components & FRAM silkscreen face UP**).
2. Plug into `M8` (along the bottom edge of the `M8 FRAM` box), matching the **`VCC`** (left, Pin 1 square pad) and **`A0`** (right, Pin 8) silkscreen markers: Left → Right = `1=VCC`, `2=GND`, `3=WP`, `4=SCL`, `5=SDA`, `6=A2`, `7=A1`, `8=A0`. (`WP` is tied to `GND` on the carrier PCB; I2C address = `0x50`.)

---

## 4. CrowPanel 5.79" Connection (`J2` + `J9`)

1. **Data Ribbon (`J2` ↔ CrowPanel `U5`):**
   - Break off one **2×10** segment from the `ZL202-80G` (2×40) male header strip to serve as the male-to-male gender changer inside the CrowPanel's female 2×10 socket `U5`.
   - Connect the factory pre-crimped `DS1052-202B2NA2060` 20-pin IDC ribbon cable between `J2` (keyed) and the CrowPanel `U5` adapter.
   - **Mandatory continuity check (power OFF):** Verify with a multimeter that `J2` pin 1 (`IO8`) connects to CrowPanel `IO8`, `J2` pin 2 (`IO3`) to `IO3`, `J2` pins 13/15/17/19 to `3V3`, and `J2` pins 14/16/18/20 to `GND`! *(All 20 pin labels are printed on the back silkscreen of `J2`.)*
2. **Power (`J9` → CrowPanel USB-C):**
   - The CrowPanel's 2×10 header `U5` has **no 5 V pin** (`3V3` only).
   - Take a short USB-C cable, cut the USB-A end, strip **red (`+5V`)** and **black (`GND`)**, and screw them into **`J9`** (`+5V` / `GND`). This powers the CrowPanel from the supercapacitor-backed `+5V` rail so it cleanly saves the odometer and draws the Power-Off screen when 12 V ignition is turned off.

---

## 5. Staged Power-On & Bring-Up Checklist

### Step A — Cold Continuity Checks (No Power, No Modules Installed)
- [ ] `J1.1 (12V_RAW)` to `J1.2 (GND)` — NOT shorted (> 10 kΩ)
- [ ] `J9.1 (+5V)` to `J9.2 (GND)` — NOT shorted
- [ ] `J2.13 (+3V3)` to `J2.14 (GND)` — NOT shorted
- [ ] `J5.3 (SGND)` to `J1.2 (GND)` — **Open circuit (∞ Ω)** *(confirms SIF galvanic isolation)*
- [ ] `J10.4 (IGND)` to `J1.2 (GND)` — **Open circuit (∞ Ω)** *(confirms FarDriver UART galvanic isolation)*
- [ ] `J11.3 (A+)` / `J11.1 (SHLD)` to `J1.2 (GND)` — **Open circuit (∞ Ω)** *(confirms JK-BMS RS485 galvanic isolation)*

### Step B — Power Stage Test (`M1` Installed ONLY, All Other Modules & CrowPanel Unplugged)
1. Apply **12.0 V** (current-limited to ~300–500 mA if using a bench supply) to **`J1`** (`+12V` / `GND`).
2. Measure voltages relative to `J1.2 (GND)`:
   - [ ] `12V_PROT` (at `J5.1`): **`~11.6–11.7 V`**
   - [ ] `+5V_BUCK` (at `M1` pin 3): **`~5.20 V`**
   - [ ] `+5V` (at `J9.1`): **`~4.85 V`**
   - [ ] `SCAP_TOP` (at `C8` `+` lead): climbs smoothly over ~30 s to **`~5.15–5.20 V`**
   - [ ] `SCAP_MID` (at `C9` `+` lead): sits at **`~2.55–2.60 V`** (half of `SCAP_TOP`)
   - [ ] `PWR_LOSS_N` (at `J2.4`): **`~2.8–3.0 V`** when 12 V is ON, drops to **`0.0 V`** immediately when 12 V is disconnected.
3. Disconnect 12 V and wait for `C8`/`C9` to discharge (or discharge through a `100 Ω` resistor across `J9`).

### Step C — Full System Smoke Test
1. Plug in `M2` (DS3231), `M3`/`M4`/`M9` (PCF8575), `M5` (MAX98357A), `M6` (TTL-RS485), `M7` (ADuM1201), `M8` (FRAM).
2. Connect CrowPanel via `J2` (IDC ribbon) + `J9` (USB-C 5 V cable).
3. Apply 12 V to `J1` and watch the serial monitor (`115200 baud`):
   - [ ] `[RTC]` DS3231 detected at `0x68`
   - [ ] `[ODO]` I2C FRAM detected at `0x50`
   - [ ] `[HARNESS]` PCF8575 detected at `0x20`
   - [ ] `[SIF]` or `[HALL]` initialized on GPIO 15
4. Test **power-loss hibernation:** Unplug 12 V from `J1` — the frontlight should cut immediately, the odometer should flush to FRAM, and the E-Paper should draw the Power-Off screen using supercapacitor energy!

---

## 6. Vehicle Wiring Notes (`J5` — FarDriver SIF vs. 3-Wire Hall Sensor)

- **Option A — 2-Wire FarDriver SIF:** Leave `J5.1 (+12V)` empty; wire FarDriver SIF signal to `J5.2 (SIF)` and FarDriver SIF return to `J5.3 (SGND)`. Full galvanic isolation is preserved.
- **Option B — Stock 3-Wire 12 V Hall Speedometer:**
  - Connect Hall sensor power → `J5.1 (+12V)`, signal → `J5.2 (SIF)`, Hall ground → `J5.3 (SGND)`.
  - Add a short (~10 mm) wire jumper between **`J5.3 (SGND)`** and **`J4.5 (GND)`** right next to it to close the 12 V return path.
  - Set `SPEED_SOURCE = SpeedSource::HALL_SENSOR` in [`src/config.h`](../../src/config.h) (or build with `-DSPEED_SOURCE_HALL`) and calibrate `HALL_WHEEL_CIRCUMFERENCE_MM` / `HALL_PULSES_PER_REV`.
