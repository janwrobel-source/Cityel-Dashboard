# CityEl Dashboard — User Guide

This guide explains how to set the **24-hour clock**, choose the **turn-signal sound**, adjust **sound volume**, set the **panel frontlight LED brightness**, calibrate the **speed & odometer multiplier**, compare the **E-Paper partial-refresh driver modes (A/B)**, and initialize the **odometer mileage** (when replacing an existing dashboard) using the buttons on the CrowPanel 5.79" E-Paper display.

---

## 1. Controls Overview

Along the edge of the CrowPanel 5.79" unit are two push-buttons and a 3-way rocker/jog switch:

| Control | Function in Normal Driving Mode |
| :--- | :--- |
| **`MENU` button** | Opens the **Settings** window and steps through **`SND`** $\rightarrow$ **`VOL`** $\rightarrow$ **`LED`** $\rightarrow$ **`SPD`** $\rightarrow$ **`EINK`** $\rightarrow$ **`ODO`** $\rightarrow$ **Done** |
| **Rocker `CONF` (center push)** | Starts **Clock Setting** (**`HOURS`** $\rightarrow$ **`MINUTES`** $\rightarrow$ **Save**), confirms/closes Settings, or unlocks & steps digits on **`ODO`** |
| **Rocker `UP` / `DOWN`** | Adjusts the currently active setting (hours, minutes, sound choice, volume, LED brightness, speed multiplier, E-Paper partial mode, or highlighted odometer digit) |
| **`EXIT` button (short tap)** | Immediately closes Clock Setting or the Settings window (and cancels any unsaved **`ODO`** edit) |
| **`EXIT` button (hold 1 s)** | Enters or exits **Bench Demo Mode** |

---

## 2. Setting the Clock (`HH:MM`)

The clock is displayed in the top-center badge of the dashboard in 24-hour format (`00:00` – `23:59`) and is backed by the onboard **DS3231 real-time clock (RTC)** coin cell.

### Step-by-Step
1. **Enter Hour Setting:** Press the rocker switch inward (**`CONF`**).
   - The **hours (`HH`)** digits invert to white-on-black in the top clock box.
   - A helper card appears at the bottom center: **`SET CLOCK: HOURS — UP/DN: Adjust   CONF: Minutes`**.
2. **Adjust Hours:** Push **`UP`** or **`DOWN`** on the rocker switch to change the hour (`00` – `23`).
   - Hold **`UP`** or **`DOWN`** for 0.5 seconds to scroll rapidly.
3. **Switch to Minutes:** Press **`CONF`** again.
   - The **minutes (`MM`)** digits invert to white-on-black, and the helper card updates to **`SET CLOCK: MINUTES — UP/DN: Adjust   CONF: Save`**.
4. **Adjust Minutes:** Push or hold **`UP`** / **`DOWN`** to set the minute (`00` – `59`).
   - Each adjustment resets seconds to `:00` and writes immediately to the DS3231 RTC.
5. **Save & Finish:** Press **`CONF`** (or tap **`EXIT`**) to return to the normal dashboard.
   - If no button is pressed for **30 seconds**, Clock Setting closes automatically with your changes already saved.

### `CLK BAT LOW` Warning
- If **`CLK BAT LOW`** appears in place of the time at startup, the DS3231 backup battery lost power while the vehicle was off (for example, a depleted or newly installed coin cell).
- Simply follow the steps above to set the current time; saving the time clears the warning flag automatically.

---

## 3. Choosing the Turn-Signal Sound

The dashboard speaker can play either a classic electromechanical relay click or a retro 1987 synth blip in sync with the left/right turn signals and hazard flashers.

### Available Blinker Sounds
- **`RELAY CLICK` (*Classic*)** — Crisp synthesized mechanical relay armature *tick / tock*.
- **`1987 C64 BLIP` (*Retro SID*)** — 1987 Commodore 64 SID-style pulse-wave *boop / beep*.

### Step-by-Step
1. **Open Settings:** Tap **`MENU`** once.
   - The centered **Settings** card opens on tab **`1. SOUND`**, showing both **`RELAY CLICK`** and **`1987 C64 BLIP`** with the active choice highlighted in solid black.
2. **Change & Preview Sound:** Push **`UP`** or **`DOWN`** on the rocker switch.
   - The selection switches immediately and **plays a live audio preview** through the dashboard speaker.
   - Your choice is **saved immediately to non-volatile FRAM** (with automatic ESP32 flash fallback if FRAM is absent), so it persists across key-off and battery disconnects.
3. **Continue or Close:**
   - Tap **`MENU`** again to move to **`2. VOLUME`**, **or**
   - Press **`CONF`** (or short-tap **`EXIT`**, or wait **30 seconds**) to close the Settings card and refresh the main dashboard.

> **Note on Power-Down Sounds:** When turning the vehicle key off after driving (or after the dashboard has been powered for at least 30 seconds), the dashboard randomly plays one of two shutdown flourishes (at your configured volume level) while drawing the CityEl park screen. Brief key flicks under 30 seconds stay silent.

---

## 4. Adjusting Sound Volume (`0%` – `100%`)

Speaker volume controls both the **turn-signal / hazard sounds** and the **power-down sound** across **11 perceptually spaced levels (`0%` MUTE to `100%` max in `10%` steps, default `100%`)**.

### Step-by-Step
1. **Open the Volume Tab:**
   - From the normal dashboard, tap **`MENU` twice** (first tap opens **`1. SOUND`**, second tap opens **`2. VOLUME`**).
2. **Adjust & Preview Volume (`0%` – `100%`):**
   - Push **`UP`** or **`DOWN`** on the rocker switch to step volume up or down by **`10%`** (hold for smooth auto-repeat).
   - Each step above `0%` **plays an immediate sample** of your selected blinker sound at the new loudness level while updating the percentage and **10-segment bar** on screen.
   - Selecting **`MUTE (0%)`** silences all blinker and power-down audio completely.
   - Every change is **saved immediately to FRAM**.
3. **Continue or Close:**
   - Tap **`MENU`** again to move to **`3. LIGHT`**, or press **`CONF`** / short-tap **`EXIT`** (or wait **30 seconds**) to finish.

---

## 5. Adjusting Panel Frontlight LED Brightness

Normally, the panel illumination LEDs turn on automatically whenever the vehicle's **Parking Lights**, **Low Beam**, or **High Beam** are active. You can set their brightness across **21 logarithmic 12-bit PWM levels (`OFF (0%)`, ultra-fine night-driving steps `0.1%`, `0.25%`, `0.5%`, `1%`, `2%`, `3%`, `5%`, `7%`, `10%`, up through `100%`, default `70%` / Step `17/20`)**.

### Step-by-Step
1. **Open the Light Brightness Tab:**
   - From the normal dashboard, tap **`MENU` three times** (**`1. SOUND`** $\rightarrow$ **`2. VOLUME`** $\rightarrow$ **`3. LIGHT`**).
2. **Live Hardware Preview:**
   - As soon as **`3. LIGHT`** is open, the dashboard **illuminates the panel LEDs live at the selected brightness level** — even if the vehicle's headlights/parking lights are currently switched off — so you can judge the exact illumination directly on the bezel.
3. **Adjust Brightness (`OFF` – `100%`, Steps `0/20` – `20/20`):**
   - Push **`UP`** or **`DOWN`** on the rocker switch to step through the 20 logarithmic brightness levels (hold for smooth auto-repeat).
   - The lower half of the scale (`Steps 1–9`: `0.1%`, `0.25%`, `0.5%`, `1%`, `2%`, `3%`, `5%`, `7%`, `10%`) gives fine-grained night-vision control for pitch-dark roads without glare.
   - The on-screen percentage readout, step counter (`Step X/20`), and **20-segment progress bar** update alongside the physical LEDs.
   - Selecting **`OFF (0%)`** keeps the panel LEDs completely dark even when vehicle lights are on.
   - Every adjustment is **saved immediately to FRAM**, so your preferred brightness is remembered permanently.
4. **Continue or Finish:**
   - Tap **`MENU`** to continue to **`SPEED`**, or press **`CONF`**, short-tap **`EXIT`**, or wait **30 seconds** without touching any buttons.
   - The Settings card closes with a clean full E-Paper refresh, and the panel LEDs return to normal vehicle-light control (staying on if your parking/headlights are on, or turning off if vehicle lights are off).

---

## 6. Calibrating the Speed & Odometer Multiplier (`SPEED`)

The **`SPEED`** multiplier scales both the **displayed speed (`km/h`)** and **accumulated odometer distance** across **`0.250x` – `2.500x` (`25.0%` – `250.0%`, default `1.000x` / `0.0%`)**, allowing fine calibration for tire size, tire pressure, tread wear, or alternate wheel-magnet counts without recompiling firmware.

### Step-by-Step
1. **Open the `SPEED` Tab:**
   - From the normal dashboard, tap **`MENU` four times** (**`SOUND`** $\rightarrow$ **`VOL`** $\rightarrow$ **`LIGHT`** $\rightarrow$ **`SPEED`**).
   - The card displays the active multiplier (e.g. **`1.000x`**), signed percentage offset (**`0.0%`**, **`+4.5%`**, **`-2.0%`**), a center-zero calibration bar, and a **live speed & effective sensor readout** (e.g. **`Live: 45 km/h  (Eff: 1420 mm/rev)`** in wheel Hall-sensor mode).
2. **Adjust the Multiplier (`0.250x` – `2.500x`):**
   - Tap **`UP`** or **`DOWN`** on the rocker switch for **fine `0.005x` (`0.5%`, `~7 mm/rev`) steps**.
   - **Hold `UP` or `DOWN` for 1.5 seconds** to accelerate automatically to **`0.025x` (`2.5%`) steps** for large ratio changes (for example, `0.500x` when using 2 wheel magnets instead of 1).
   - Example GPS calibration: if the dashboard shows `45 km/h` while GPS shows `47 km/h`, increase the multiplier by $+4.5\%$ (`47 / 45 = 1.044`) to **`1.045x`**.
   - Every adjustment updates the live `km/h` readout immediately and is **saved automatically to FRAM**.
3. **Continue or Finish:**
   - Tap **`MENU`** to move to **`EINK`**, or press **`CONF`**, short-tap **`EXIT`**, or wait **30 seconds** for the card to close automatically.

---

## 7. Switching E-Paper Partial Refresh Modes (`EINK` — In-Car A/B Comparison)

The **`EINK`** tab lets you switch live in the vehicle between the two SSD1683 partial-refresh strategies — both keeping the HV charge pumps warm during active blinker bursts and powering them off automatically **1.5 seconds** after updates stop:

- **`OTP KEEP-ALIVE` (*Mode A*)** — Uses the SSD1683's factory temperature-compensated OTP partial waveform (`0x22 = 0xFC`).
- **`FAST RAM LUT` (*Mode B*)** — Uploads a custom 227-byte 100 Hz differential waveform (`0x32` + `0x22 = 0xCC`) scaled dynamically from the in-panel SSD1683 **`0x1B` thermometer** (with DS3231 **`RTC`** fallback and automatic `< +3 °C` cold-weather OTP protection).

### Step-by-Step
1. **Open the `EINK` Tab:**
   - Tap **`MENU` five times** (**`SND`** $\rightarrow$ **`VOL`** $\rightarrow$ **`LED`** $\rightarrow$ **`SPD`** $\rightarrow$ **`EINK`**).
   - Below the **`Mode A`** and **`Mode B`** cards, a live telemetry line displays the measured temperature, active sensor (`0x1B` in-panel vs. `RTC`), and current waveform mode or estimated pulse duration (for example, **`Temp: 23.5 C (0x1B)  |  Pulse ~150 ms`**).
2. **Toggle Mode A / Mode B:**
   - Push **`UP`** or **`DOWN`** on the rocker switch to toggle immediately between **`OTP KEEP-ALIVE` (*Mode A*)** and **`FAST RAM LUT` (*Mode B*)**.
   - The new mode takes effect on that very screen update and is **saved immediately to FRAM**.
3. **Continue or Close:**
   - Tap **`MENU`** to continue to **`ODO`**, or press **`CONF`**, short-tap **`EXIT`**, or wait **30 seconds** to return to the dashboard and test the blinkers on the road.

---

## 8. Setting Initial Odometer Mileage (`ODO` — Dashboard Replacement Only)

> **Important:** As shown on the **`ODO`** screen (*"Only use to set correct mileage when replacing an old dashboard."*), this option is intended solely for transferring your vehicle's true accumulated mileage when installing or replacing a dashboard. To prevent accidental edits, **`ODO` opens in a locked state** and can only be unlocked while the vehicle is stationary (`0 km/h`).

### Step-by-Step
1. **Open the `ODO` Tab:**
   - With the vehicle stopped (`0 km/h`), tap **`MENU` six times** (**`SND`** $\rightarrow$ **`VOL`** $\rightarrow$ **`LED`** $\rightarrow$ **`SPD`** $\rightarrow$ **`EINK`** $\rightarrow$ **`ODO`**).
   - The current mileage (`000000.0` – `999999.9 km`) and the dashboard-replacement advisory note are displayed in locked view (**`Press CONF to unlock mileage editor`**).
2. **Unlock Digit-by-Digit Editor:**
   - Press **`CONF`** once.
   - The leftmost whole-kilometer digit (`100,000 km` place) highlights in solid black with **`▲` / `▼`** arrows above and below it.
3. **Set Each Digit (`0` – `9`):**
   - Push **`UP`** or **`DOWN`** on the rocker switch to spin the highlighted digit (`0` – `9`).
   - Press **`CONF`** to move right to the next digit (`100,000` $\rightarrow$ `10,000` $\rightarrow$ `1,000` $\rightarrow$ `100` $\rightarrow$ `10` $\rightarrow$ `1` $\rightarrow$ `.1` tenths).
4. **Save or Cancel:**
   - **Save:** On the final tenths digit (`.0` – `.9`), press **`CONF`** (`CONF: Save`) to write the new mileage into both CRC32-protected FRAM slots and return to the main dashboard.
   - **Cancel without saving:** At any point before the final `CONF: Save`, short-tap **`EXIT`** or tap **`MENU`** (or let the 30-second idle timer expire) to discard edits and leave your stored FRAM mileage untouched.

---

## 9. Bench Demo Mode (Testing Without Vehicle Signals)

For bench demonstrations or showroom testing without affecting real vehicle data:

- **Enter Demo Mode:** Press and **hold `EXIT` for 1 second**.
  - Populates sample telemetry on screen without modifying the hardware **FRAM odometer**, **saved FRAM settings**, or **DS3231 RTC**.
  - While in Demo Mode: short-tap **`EXIT`** to step through sample speeds/currents/gears, or tap **`MENU`** to preview the power-off screen and shutdown sound.
- **Return to Live Vehicle Telemetry:** Press and **hold `EXIT` for 1 second** again. Your real clock, odometer, saved blinker sound, saved sound volume, and saved LED brightness are restored immediately.
