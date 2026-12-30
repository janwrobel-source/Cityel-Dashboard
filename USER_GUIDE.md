# CityEl Dashboard — User Guide

This guide explains how to set the **24-hour clock**, choose the **turn-signal sound**, and adjust the **panel frontlight LED brightness** using the buttons on the CrowPanel 5.79" E-Paper display.

---

## 1. Controls Overview

Along the edge of the CrowPanel 5.79" unit are two push-buttons and a 3-way rocker/jog switch:

| Control | Function in Normal Driving Mode |
| :--- | :--- |
| **`MENU` button** | Opens the **Settings** window and steps through **`1. SOUND`** $\rightarrow$ **`2. BRIGHTNESS`** $\rightarrow$ **Done** |
| **Rocker `CONF` (center push)** | Starts **Clock Setting** (**`HOURS`** $\rightarrow$ **`MINUTES`** $\rightarrow$ **Save**), or confirms & closes an open Settings window |
| **Rocker `UP` / `DOWN`** | Adjusts the currently active setting (hours, minutes, sound choice, or LED brightness) |
| **`EXIT` button (short tap)** | Immediately closes Clock Setting or the Settings window |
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
   - Tap **`MENU`** again to move to **`2. BRIGHTNESS`**, **or**
   - Press **`CONF`** (or short-tap **`EXIT`**, or wait **10 seconds**) to close the Settings card and refresh the main dashboard.

> **Note on Power-Down Sounds:** When turning the vehicle key off after driving (or after the dashboard has been powered for at least 30 seconds), the dashboard randomly plays one of two shutdown flourishes while drawing the CityEl park screen. Brief key flicks under 30 seconds stay silent.

---

## 4. Adjusting Panel Frontlight LED Brightness

Normally, the panel illumination LEDs turn on automatically whenever the vehicle's **Parking Lights**, **Low Beam**, or **High Beam** are active. You can set their brightness across **11 levels (`0%` to `100%` in `10%` steps, default `70%`)**.

### Step-by-Step
1. **Open the Brightness Tab:**
   - From the normal dashboard, tap **`MENU` twice** (first tap opens **`1. SOUND`**, second tap opens **`2. BRIGHTNESS`**).
2. **Live Hardware Preview:**
   - As soon as **`2. BRIGHTNESS`** is open, the dashboard **illuminates the panel LEDs live at the selected brightness level** — even if the vehicle's headlights/parking lights are currently switched off — so you can judge the exact illumination directly on the bezel.
3. **Adjust Brightness (`0%` – `100%`):**
   - Push **`UP`** or **`DOWN`** on the rocker switch to step brightness up or down by **`10%`** (hold for smooth auto-repeat).
   - The on-screen percentage readout and **10-segment progress bar** update alongside the physical LEDs.
   - Selecting **`OFF (0%)`** keeps the panel LEDs completely dark even when vehicle lights are on.
   - Every adjustment is **saved immediately to FRAM**, so your preferred brightness is remembered permanently.
4. **Finish & Exit:**
   - Tap **`MENU`**, press **`CONF`**, short-tap **`EXIT`**, or wait **10 seconds** without touching any buttons.
   - The Settings card closes with a clean full E-Paper refresh, and the panel LEDs return to normal vehicle-light control (staying on if your parking/headlights are on, or turning off if vehicle lights are off).

---

## 5. Bench Demo Mode (Testing Without Vehicle Signals)

For bench demonstrations or showroom testing without affecting real vehicle data:

- **Enter Demo Mode:** Press and **hold `EXIT` for 1 second**.
  - Populates sample telemetry on screen without modifying the hardware **FRAM odometer**, **saved FRAM settings**, or **DS3231 RTC**.
  - While in Demo Mode: short-tap **`EXIT`** to step through sample speeds/currents/gears, or tap **`MENU`** to preview the power-off screen and shutdown sound.
- **Return to Live Vehicle Telemetry:** Press and **hold `EXIT` for 1 second** again. Your real clock, odometer, saved blinker sound, and saved LED brightness are restored immediately.
