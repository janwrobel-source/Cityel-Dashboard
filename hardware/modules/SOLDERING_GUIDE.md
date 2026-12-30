# CityEl Dashboard (Option 3) — Soldering & Assembly Guide

Step-by-step manual assembly, soldering, module preparation, and staged bring-up guide for the **CityEl Dashboard Option 3 Carrier PCB (Rev 3 — Direct CityEl MATE-N-LOK Harness Edition)** (`199.82 × 94.26 mm`, 100% within [`board_shape.dxf`](../../board_shape.dxf) height & top-chamfer limits and right-shifted so `0 mm` overhangs left of the mounting holes, leaving all CrowPanel switches reachable without unmounting the PCB, 2-layer THT, [`cityel_dashboard_modules.kicad_pcb`](cityel_dashboard_modules.kicad_pcb)).

> **Board Reference Orientation:** Throughout this guide, **"Top"** means the top edge carrying the two soldered-in CityEl Universal MATE-N-LOK sockets (`J3` 15-pin + `J4` 6-pin), looking at the **Front (component/module) side** of the PCB (`F1`/`D1`/`D2`/`ADuM1201` near the left mounting holes, `J10` + `J8` + `J11` + `J9` along the bottom edge, and `M5` + `TTL-RS485` + `MP1584`/`M1` + `C8`/`C9` filling the right wing).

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

### Stage 6 — Shrouded 2×10 IDC Header (`J2`), Jumper (`JP1`) & MOSFET (`Q1`)

| Ref | Part | Orientation (Front View, `J3`/`J4` at Top) |
|---|---|---|
| `J2` | **T821-1-20-S1** (2×10 shrouded IDC) | **Keying notch faces LEFT** (odd pins `1, 3..19` on left: `IO8` top-left → `3V3` bottom-left; matches back silkscreen!) |
| `JP1` | **1×02 2.54 mm male header** *(break 2 pins from `ZL202-80G`)* | **Close** with a 2.54 mm shunt jumper (or wire bridge) for stock CityEl Hall speedometer (`J3-3` + `J3-13` `GND`); leave **OPEN** for isolated 2-wire FarDriver `SIF` (`J3-3` + `J3-6` `SGND`). |
| `Q1` | **IRLZ44N** (TO-220 N-MOSFET) | **Metal heatsink tab faces UP** (toward `U3`; left-to-right pins: `Gate`, `Drain`, `Source`) |

---

### Stage 7 — CityEl Universal MATE-N-LOK Sockets (`J3`, `J4`) & Auxiliary Screw Terminals (`J8`–`J11`)

#### 7A. Native CityEl Harness Headers (`J3` 15-Pin & `J4` 6-Pin — CHECK PIN-1 CORNER!)
Both headers include the optional `1.80 mm` polarizing hole, so **either** standard TE headers (`350434-1` / `350431-1`) **or** polarized TE headers (`641975-1` / `641970-1`) drop right in:

| Ref | TE Part Number | Mates With | Pin-1 & Latch Orientation (Front View, `J3`/`J4` at Top) |
|---|---|---|---|
| **`J3`** | **`350434-1`** / `350714-1` / `641975-1` (`3×5`, `6.35 mm`) | CityEl `J3` 15-pin plug (`350736-1`) | **Pin 1 = BOTTOM-RIGHT** (square pad + thick silkscreen corner bracket; latches on **LEFT** & **RIGHT** short ends; D-shaped cavities `1` & `2` at bottom-right and middle-right) |
| **`J4`** | **`350431-1`** / `350711-1` / `641970-1` (`2×3`, `6.35 mm`) | CityEl `J4` 6-pin plug (`350715-1`) | **Pin 1 = TOP-RIGHT** (square pad + thick silkscreen corner bracket; latches on **TOP** & **BOTTOM** edges; D-shaped cavities `1` & `2` at top-right and top-middle) |

#### 7B. Auxiliary 5.08 mm Screw Terminals (`J8`, `J9`, `J10`, `J11` — 13 Poles Total)
You need **`5× MKDSN2.5/2-5.08`** (2-pin) and **`1× MKDSN2.5/3-5.08`** (3-pin) = **13 poles total**. Slide interlocking 2-pin blocks together **before** inserting into the PCB:

| Ref | Poles | Interlock Combination | Wire Entry Direction |
|---|---:|---|---|
| `J9` (`USB_5V_OUT`) | 2 | `1× 2-pin` | Faces **BOTTOM** (outward bottom edge, right of `J11`) |
| `J10` (`FARD_UART_ISO`) | 4 | `2-pin + 2-pin` | Faces **BOTTOM** (outward bottom edge) |
| `J8` (`FRONTLIGHT_2x3V`) | 4 | `2-pin + 2-pin` | Faces **BOTTOM** (outward bottom edge) |
| `J11` (`JKBMS_RS485_ISO`) | 3 | `1× 3-pin` | Faces **BOTTOM** (outward bottom edge) |

---

### Stage 8 — Supercapacitors (`C8`, `C9`) *(CHECK POLARITY!)*

- **Part:** 2× `HV1020-2R7505-R` (`5 F 2.7 V`, radial Ø10 × 31.5 mm, 5.0 mm pitch).
- **Polarity (Front View, outer right wing — `C8` upper, `C9` lower):**
  - `C8`: **`+` (longer lead) LEFT** (`SCAP_TOP`), **`-` (stripe) RIGHT** (`SCAP_MID`)
  - `C9`: **`+` (longer lead) LEFT** (`SCAP_MID`), **`-` (stripe) RIGHT** (`GND`)
- **Enclosure height note:** These capacitors are `31.5 mm` tall when mounted upright. If your 3D-printed enclosure is shallower, you can gently bend their leads 90° so they lie flat toward the outer right wing — just ensure the exposed leads don't touch nearby pads.

---

## 3. Preparing & Installing the 7 Breakout Modules

> **Do NOT plug any module into the carrier PCB until you finish its bench prep below!**

### 1. `M1` — MP1584EN 3 A Buck Converter *(CRITICAL BENCH ADJUSTMENT)*
1. **Before connecting to the carrier PCB**, wire 12 V DC to `IN+` / `IN-` on the MP1584EN and connect a multimeter to `OUT+` / `OUT-`.
2. Turn the tiny brass trimpot slowly until the output reads **`5.20 V`** (`±0.05 V`).
   - *Why `5.20 V`?* Schottky diode `D3` drops `~0.35 V` under load, placing the CrowPanel `+5V` rail at **`~4.85 V`** and charging the two series 2.7 V supercaps to **`2.60 V/cell`** (safely under their `2.70 V` max rating).
3. Put a tiny dab of nail polish or hot glue on the trimpot screw so vehicle vibration cannot drift it.
4. **Mount flat & wire outside the outline:** The `17 × 22 mm` **`MP1584 BUCK`** silkscreen box in the right wing (immediately right of `TTL-RS485 V1`) is completely pad-free and via-free, while the 4 connection points **`M1`** (Left → Right: **`1=IN+`**, **`2=IN-`**, **`3=OUT+`**, **`4=OUT-`**, labeled on both front and back silkscreen) sit **outside and directly below** the box:
   - **Option A — Unpluggable 4-pin pigtail (recommended):** Solder the 4-pin female socket into `M1`, solder four short (`~20 mm`) 20–22 AWG insulated wires from a `1×4` male header to the `MP1584EN` corner pads, stick the `MP1584EN` flat onto the empty `MP1584 BUCK` rectangle with double-sided foam tape, and plug the 4-pin connector into `M1`.
   - **Option B — Direct wire solder (lowest profile):** Leave the `M1` female socket off during Stage 5, foam-tape the `MP1584EN` flat inside the `MP1584 BUCK` box, and solder four short 20–22 AWG wires directly from the `MP1584EN` corner pads into the four `M1` through-holes below it (double-check `IN+`/`OUT+` polarity before powering up!).

### 2. `M2` — DS3231 (ZS-042) I2C RTC *(CR2032 MODIFICATION)*
1. **If using a standard non-rechargeable CR2032 coin cell:** Desolder and remove either the tiny **orange glass diode** or the adjacent **`201` (`200 Ω`) charging resistor** right next to the `VCC` pin on the ZS-042 board (see [`ds3231_cr2032_mod.jpg`](ds3231_cr2032_mod.jpg)). *(Leave the nearby power LED and `102` resistor alone — or optionally remove the power LED if you want to save ~2 mA.)*
   ![DS3231 ZS-042 CR2032 modification](ds3231_cr2032_mod.jpg)
2. Check pin alignment with `M2` socket (Left → Right along the top of the vertical `M2 DS3231 ZS-042` box): `1=32K`, `2=SQW`, `3=SCL`, `4=SDA`, `5=VCC`, `6=GND`.
   - Plug the factory right-angle header directly into `M2` so the `ZS-042` board lies flat downward inside the `22 × 38 mm` silkscreen rectangle (between `MH3` and `MH2`), or swap for a straight `1×6` male header if vertical mounting is preferred.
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

### Step A — Cold Continuity Checks (No Power, No Modules Installed, `JP1` Open)
- [ ] `J3-14 (+12V)` to `J3-13 (GND)` — NOT shorted (> 10 kΩ)
- [ ] `J9.1 (+5V)` to `J9.2 (GND)` — NOT shorted
- [ ] `J2.13 (+3V3)` to `J2.14 (GND)` — NOT shorted
- [ ] `J3-6 (SGND)` to `J3-13 (GND)` (with `JP1` open) — **Open circuit (∞ Ω)** *(confirms SIF galvanic isolation)*
- [ ] `J10.4 (IGND)` to `J3-13 (GND)` — **Open circuit (∞ Ω)** *(confirms FarDriver UART galvanic isolation)*
- [ ] `J11.3 (A+)` / `J11.1 (SHLD)` to `J3-13 (GND)` — **Open circuit (∞ Ω)** *(confirms JK-BMS RS485 galvanic isolation)*

### Step B — Power Stage Test (`M1` Installed ONLY, All Other Modules & CrowPanel Unplugged)
1. Apply **12.0 V** (current-limited to ~300–500 mA if using a bench supply) to **`J3-14 (+12V)`** and **`J3-13 (GND)`**.
2. Measure voltages relative to `J3-13 (GND)`:
   - [ ] `12V_PROT` (at `D2` cathode / `M1` pin 1): **`~11.6–11.7 V`**
   - [ ] `+5V_BUCK` (at `M1` pin 3): **`~5.20 V`**
   - [ ] `+5V` (at `J9.1`): **`~4.85 V`**
   - [ ] `SCAP_TOP` (at `C8` `+` lead): climbs smoothly over ~30 s to **`~5.15–5.20 V`**
   - [ ] `SCAP_MID` (at `C9` `+` lead): sits at **`~2.55–2.60 V`** (half of `SCAP_TOP`)
   - [ ] `PWR_LOSS_N` (at `J2.4`): **`~2.8–3.0 V`** when 12 V is ON, drops to **`0.0 V`** immediately when 12 V is disconnected.
3. Disconnect 12 V and wait for `C8`/`C9` to discharge (or discharge through a `100 Ω` resistor across `J9`).

### Step C — Full System Smoke Test
1. Plug in `M2` (DS3231), `M3`/`M4`/`M9` (PCF8575), `M5` (MAX98357A), `M6`+`M11` (TTL-RS485), `M7`+`M10` (ADuM1201), `M8` (FRAM).
2. Connect CrowPanel via `J2` (IDC ribbon) + `J9` (USB-C 5 V cable).
3. Apply 12 V to `J3-14` / `GND` to `J3-13` and watch the serial monitor (`115200 baud`):
   - [ ] `[RTC]` DS3231 detected at `0x68`
   - [ ] `[ODO]` I2C FRAM detected at `0x50`
   - [ ] `[IO]` PCF8575 detected at `0x20`
   - [ ] `[SIF]` or `[HALL]` initialized on GPIO 15
4. Test **power-loss hibernation:** Disconnect 12 V from `J3-14` — the frontlight should cut immediately, the odometer should flush to FRAM, and the E-Paper should draw the Power-Off screen using supercapacitor energy!

---

## 6. CityEl Harness Connector Pinout (`J3` 15-Pin & `J4` 6-Pin)

Both original CityEl instrument-cluster plugs snap directly into `J3` (`350736-1` → `350434-1`) and `J4` (`350715-1` → `350431-1`). To bring the two switch signals that were not on the stock instrument PCB into `J3`, crimp a TE **`350550-1`** female socket contact onto each wire and snap them into the empty `J3-2` and `J3-4` cavities:

### `J3` — 15-Pin Universal MATE-N-LOK (`3×5` Matrix)
| Pin | Stock CityEl Wire | Dashboard Signal | Notes |
|---:|---|---|---|
| **1** | `RT` (36 V constant F5) | *NC (isolated)* | Left open so dashboard draws 0 mA when ignition is OFF |
| **2** | *(Empty in stock harness)* | **`LOW_BEAM` (`P03`)** | **Add wire from `J22-2` (`GE`, +12 V active)** using TE `350550-1` socket contact |
| **3** | `HR` (Wheel speed pulse) | **`SPEED / SIF` (`IO15`)** | Stock 0–12 V Hall speedometer pulse **or** FarDriver `SIF` |
| **4** | *(Empty in stock harness)* | **`FAN_2` (`P11`)** | **Add wire from `S3-11` (`BL-GE`, 0 V active-LOW)** using TE `350550-1` socket contact |
| **5** | `LI-WS` (0–2 V cap meter) | *NC (isolated)* | Unused (replaced by JK-BMS RS485 telemetry on `J11`) |
| **6** | *(Empty in stock harness)* | **`SGND` (`SIF` iso return)** | Optional isolated return for 2-wire FarDriver `SIF` (leave `JP1` open); unused for stock Hall sensor (close `JP1`) |
| **7** | `GN-SW` | **`TURN_RIGHT` (`P01`)** | +12 V active |
| **8** | `SW-RT` | **`HAZARD` (`P07`)** | +12 V active |
| **9** | `WS` | **`HIGH_BEAM` (`P04`)** | +12 V active |
| **10** | `BR-RT` | **`FAN_1` (`P10`)** | 0 V active-LOW (`D6` blocks 36 V off-state) |
| **11** | `R-WS` / `GR-WS` | **`HEAT_2` (`P13`)** | +36 V active (`R22 = 10 kΩ`) |
| **12** | `GN-WS` | **`HEAT_1` (`P12`)** | +36 V active (`R21 = 10 kΩ`) |
| **13** | `SW` | **`GND` (`0 V`)** | Main dashboard 0 V ground |
| **14** | `GN` (Fuse F2) | **`+12V` (`12V_RAW`)** | Switched +12 V ignition power input (feeds `F1` → `M1` buck + `PWR_LOSS_N`) |
| **15** | `GR` | **`PARKING_LT` (`P02`)** | +12 V instrument illumination / parking lights |

### `J4` — 6-Pin Universal MATE-N-LOK (`2×3` Matrix)
| Pin | Stock CityEl Wire | Dashboard Signal | Notes |
|---:|---|---|---|
| **1** | `SW-WS` | **`TURN_LEFT` (`P00`)** | +12 V active |
| **2** | `GE-BR` | **`BRAKE_FLUID` (`P06`)** | +12 V active (low brake fluid warning) |
| **3** | `RT-WS` | **`HANDBRAKE` (`P05`)** | +12 V active |
| **4–6** | `NC`, `LI-WS`, `BL-WS` | *NC (isolated)* | Unused legacy capacity/charger indicator lamps |

### Speedometer Mode Selection (`JP1` Jumper Next to `U4`)
- **Stock CityEl Hall Speedometer (via `J3-3`):** Install a 2.54 mm jumper cap (or wire bridge) across **`JP1`** (`HALL:JMP`) so optocoupler `U4` uses `J3-13 (GND)` as its return path, and set `SPEED_SOURCE = SpeedSource::HALL_SENSOR` in [`src/config.h`](../../src/config.h).
- **2-Wire FarDriver SIF (Galvanically Isolated):** Leave **`JP1` OPEN** (`SIF:OPEN`), feed FarDriver `SIF` into `J3-3` and FarDriver `SGND` into `J3-6`, and keep `SPEED_SOURCE = SpeedSource::FARDRIVER_SIF`.
