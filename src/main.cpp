#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_sleep.h>
#include "button_input.h"
#include "config.h"
#include "dashboard_renderer.h"
#include "demo_state.h"
#include "fardriver_sif.h"
#include "front_light.h"
#include "hall_speedometer.h"
#include "harness_io.h"
#include "jkbms.h"
#include "odometer.h"
#include "pins.h"
#include "rtc_clock.h"
#include "sound_clicks.h"
#include "user_settings.h"

DashboardDisplay display(
    CityElEpd579(EPD_CS_PIN, EPD_DC_PIN, EPD_RST_PIN, EPD_BUSY_PIN, EPD_SCK_PIN, EPD_MOSI_PIN)
);

CityElState car;
uint32_t last_full_refresh_ms = 0;

namespace {

portMUX_TYPE display_mux = portMUX_INITIALIZER_UNLOCKED;
SemaphoreHandle_t display_mutex = nullptr;
TaskHandle_t display_task_handle = nullptr;
CityElState pending_car_snapshot;
CityElState last_rendered_snapshot;
bool has_rendered_snapshot = false;
bool pending_redraw = false;
bool pending_full_refresh = false;

struct BlinkerVisualLatch {
    bool unshown_pulse = false;     // Rising edge occurred since indicator was last drawn ON
    bool saw_off_while_lit = false; // Signal went LOW after indicator began drawing ON
    bool prev_raw = false;
    uint32_t last_on_ms = 0;
};

BlinkerVisualLatch latch_turn_left;
BlinkerVisualLatch latch_turn_right;
BlinkerVisualLatch latch_hazard;

void resetBlinkerLatchesLocked(const CityElState &state) {
    uint32_t now = millis();
    latch_turn_left  = { false, false, state.turn_left,     state.turn_left     ? now : 0 };
    latch_turn_right = { false, false, state.turn_right,    state.turn_right    ? now : 0 };
    latch_hazard     = { false, false, state.hazard_lights, state.hazard_lights ? now : 0 };
}

void recordBlinkerEdgeLocked(BlinkerVisualLatch &latch, bool raw_now, bool rendered_lit, uint32_t now) {
    if (raw_now) {
        latch.last_on_ms = now;
        if (!latch.prev_raw) {
            latch.unshown_pulse = true;
        }
    } else if (rendered_lit) {
        latch.saw_off_while_lit = true;
    }
    latch.prev_raw = raw_now;
}

bool resolveBlinkerDisplayBitLocked(BlinkerVisualLatch &latch, bool raw_now, bool rendered_lit, uint32_t now) {
    bool latch_fresh = latch.unshown_pulse && ((now - latch.last_on_ms) <= BLINKER_LATCH_EXPIRY_MS);
    if (!latch_fresh) {
        latch.unshown_pulse = false;
    }

    if (!rendered_lit) {
        // Screen currently shows OFF: draw ON if live signal is HIGH or an unseen pulse just occurred
        if (raw_now || latch_fresh) {
            latch.unshown_pulse = false;
            latch.saw_off_while_lit = !raw_now;
            return true;
        }
        return false;
    }

    // Screen currently shows ON: force an OFF blink phase if signal is LOW or cycled OFF->ON mid-refresh
    if (!raw_now || latch.saw_off_while_lit) {
        latch.saw_off_while_lit = false;
        return false;
    }
    return true;
}

bool isTopBarEqual(const CityElState &a, const CityElState &b) {
    return a.turn_left       == b.turn_left &&
           a.turn_right      == b.turn_right &&
           a.hazard_lights   == b.hazard_lights &&
           a.parking_lights  == b.parking_lights &&
           a.low_beam        == b.low_beam &&
           a.high_beam       == b.high_beam &&
           a.handbrake       == b.handbrake &&
           a.brake_fluid_err == b.brake_fluid_err &&
           a.charger_conn    == b.charger_conn &&
           a.isOverheated()  == b.isOverheated() &&
           a.clock_hour      == b.clock_hour &&
           a.clock_min       == b.clock_min &&
           a.clock_set_mode  == b.clock_set_mode &&
           a.rtc_battery_low == b.rtc_battery_low;
}

bool isBodyEqual(const CityElState &a, const CityElState &b) {
    if (a.power_off != b.power_off) return false;
    if (a.settings_mode != b.settings_mode) return false;
    if (a.settings_mode != SettingsMode::NONE) {
        return a.blinker_sound             == b.blinker_sound &&
               a.startup_sound_enabled     == b.startup_sound_enabled &&
               a.shutdown_sound_enabled    == b.shutdown_sound_enabled &&
               a.sound_volume_level        == b.sound_volume_level &&
               a.frontlight_level          == b.frontlight_level &&
               a.speed_multiplier_permille == b.speed_multiplier_permille &&
               a.epd_partial_mode          == b.epd_partial_mode &&
               a.odo_edit_active           == b.odo_edit_active &&
               a.odo_edit_digit            == b.odo_edit_digit &&
               a.odo_edit_tenths           == b.odo_edit_tenths &&
               a.odometer_km               == b.odometer_km &&
               a.odo_tenths                == b.odo_tenths &&
               (a.settings_mode != SettingsMode::SPEED_CALIB || a.speed_kmh == b.speed_kmh) &&
               (a.settings_mode != SettingsMode::ODOMETER || (a.speed_kmh == 0) == (b.speed_kmh == 0));
    }
    return a.speed_kmh      == b.speed_kmh &&
           a.odometer_km    == b.odometer_km &&
           a.odo_tenths     == b.odo_tenths &&
           a.battery_soc    == b.battery_soc &&
           a.current_amps   == b.current_amps &&
           a.gear           == b.gear &&
           a.fan_level      == b.fan_level &&
           a.heat_level     == b.heat_level &&
           a.clock_set_mode == b.clock_set_mode;
}

bool isVisuallyEqual(const CityElState &a, const CityElState &b) {
    if (a.power_off && b.power_off) {
        return a.odometer_km == b.odometer_km && a.odo_tenths == b.odo_tenths;
    }
    return isBodyEqual(a, b) && isTopBarEqual(a, b);
}

void enterDeepSleepUntilPowerReturns() {
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(PWR_LOSS_PIN), 1);
    esp_deep_sleep_start();
}

bool isPowerLostDebounced() {
    if (digitalRead(PWR_LOSS_PIN) != LOW) return false;
    uint32_t start_ms = millis();
    while (millis() - start_ms < 20) {
        if (digitalRead(PWR_LOSS_PIN) != LOW) return false;
        delay(1);
    }
    return true;
}

void displayTask(void * /*param*/) {
    uint32_t last_epd_activity_ms = 0;

    for (;;) {
        TickType_t wait_ticks = portMAX_DELAY;
        if (display.epd2.isPowerOn()) {
            uint32_t elapsed_ms = millis() - last_epd_activity_ms;
            wait_ticks = (elapsed_ms >= EPD_IDLE_POWEROFF_MS)
                       ? 0
                       : pdMS_TO_TICKS(EPD_IDLE_POWEROFF_MS - elapsed_ms);
        }

        uint32_t notified = ulTaskNotifyTake(pdTRUE, wait_ticks);
        if (notified == 0) {
            bool queued = false;
            portENTER_CRITICAL(&display_mux);
            queued = pending_redraw;
            portEXIT_CRITICAL(&display_mux);

            if (!queued) {
                if (xSemaphoreTake(display_mutex, portMAX_DELAY) == pdTRUE) {
                    if (display.epd2.isPowerOn()) {
                        display.powerOff();
                    }
                    xSemaphoreGive(display_mutex);
                }
                continue;
            }
        }

        // Coalesce closely-spaced optocoupler bits (e.g. Hazard + Left + Right arriving a few ms apart)
        if (EPD_COALESCE_IDLE_MS > 0) {
            vTaskDelay(pdMS_TO_TICKS(EPD_COALESCE_IDLE_MS));
        }

        for (;;) {
            CityElState snap;
            CityElState prev_snap;
            bool had_prev = false;
            bool do_redraw = false;
            bool do_full = false;

            portENTER_CRITICAL(&display_mux);
            if (pending_redraw) {
                snap = pending_car_snapshot;
                prev_snap = last_rendered_snapshot;
                had_prev = has_rendered_snapshot;
                do_full = pending_full_refresh;
                pending_redraw = false;
                pending_full_refresh = false;

                bool needs_followup = false;
                if (!snap.power_off && !CityElDemo::isActive() && had_prev) {
                    uint32_t now = millis();
                    snap.turn_left = resolveBlinkerDisplayBitLocked(
                        latch_turn_left, snap.turn_left, prev_snap.turn_left, now);
                    snap.turn_right = resolveBlinkerDisplayBitLocked(
                        latch_turn_right, snap.turn_right, prev_snap.turn_right, now);
                    snap.hazard_lights = resolveBlinkerDisplayBitLocked(
                        latch_hazard, snap.hazard_lights, prev_snap.hazard_lights, now);

                    // Keep a follow-up wakeup armed if an ON display frame still needs to return OFF (or show a queued pulse)
                    needs_followup =
                        (snap.turn_left     != pending_car_snapshot.turn_left) ||
                        (snap.turn_right    != pending_car_snapshot.turn_right) ||
                        (snap.hazard_lights != pending_car_snapshot.hazard_lights) ||
                        latch_turn_left.unshown_pulse ||
                        latch_turn_right.unshown_pulse ||
                        latch_hazard.unshown_pulse;
                }

                if (do_full || !had_prev || !isVisuallyEqual(prev_snap, snap)) {
                    last_rendered_snapshot = snap;
                    has_rendered_snapshot = true;
                    do_redraw = true;
                    if (needs_followup) {
                        pending_redraw = true;
                    }
                }
            }
            portEXIT_CRITICAL(&display_mux);

            if (!do_redraw) break;

            if (xSemaphoreTake(display_mutex, portMAX_DELAY) == pdTRUE) {
                display.epd2.setPartialMode(snap.epd_partial_mode);
                bool top_bar_only = !do_full && had_prev &&
                                    !snap.power_off && !prev_snap.power_off &&
                                    isBodyEqual(prev_snap, snap) &&
                                    !isTopBarEqual(prev_snap, snap);
                if (top_bar_only) {
                    renderDashboardTopBar(display, snap);
                } else {
                    renderDashboard(display, snap, do_full);
                }
                last_epd_activity_ms = millis();
                xSemaphoreGive(display_mutex);
            }
        }
    }
}

void updateBlinkerLatches(const CityElState &state, bool demo_active) {
    uint32_t now = millis();
    bool wake_display = false;

    portENTER_CRITICAL(&display_mux);
    if (state.power_off || demo_active) {
        resetBlinkerLatchesLocked(state);
    } else {
        bool prev_ul = latch_turn_left.unshown_pulse;
        bool prev_ur = latch_turn_right.unshown_pulse;
        bool prev_uh = latch_hazard.unshown_pulse;

        recordBlinkerEdgeLocked(latch_turn_left,  state.turn_left,     last_rendered_snapshot.turn_left,     now);
        recordBlinkerEdgeLocked(latch_turn_right, state.turn_right,    last_rendered_snapshot.turn_right,    now);
        recordBlinkerEdgeLocked(latch_hazard,     state.hazard_lights, last_rendered_snapshot.hazard_lights, now);

        if ((!prev_ul && latch_turn_left.unshown_pulse) ||
            (!prev_ur && latch_turn_right.unshown_pulse) ||
            (!prev_uh && latch_hazard.unshown_pulse)) {
            pending_car_snapshot = state;
            pending_redraw = true;
            wake_display = true;
        }
    }
    portEXIT_CRITICAL(&display_mux);

    if (wake_display && display_task_handle != nullptr) {
        xTaskNotifyGive(display_task_handle);
    }
}

bool hasActiveOrLatchedBlinkers(const CityElState &state) {
    if (state.turn_left || state.turn_right || state.hazard_lights) return true;
    bool recent = false;
    portENTER_CRITICAL(&display_mux);
    uint32_t now = millis();
    auto isRecent = [now](const BlinkerVisualLatch &l) {
        return l.unshown_pulse || (l.last_on_ms != 0 && (now - l.last_on_ms <= BLINKER_QUIET_HOLDOFF_MS));
    };
    recent = isRecent(latch_turn_left) || isRecent(latch_turn_right) || isRecent(latch_hazard);
    portEXIT_CRITICAL(&display_mux);
    return recent;
}

void requestDashboardRedraw(const CityElState &state, bool full_refresh) {
    portENTER_CRITICAL(&display_mux);
    pending_car_snapshot = state;
    pending_redraw = true;
    if (full_refresh) {
        pending_full_refresh = true;
    }
    portEXIT_CRITICAL(&display_mux);

    if (display_task_handle != nullptr) {
        xTaskNotifyGive(display_task_handle);
    }
}

void checkHardwarePowerLoss(CityElState &state) {
    static uint32_t low_since_ms = 0;

    if (digitalRead(PWR_LOSS_PIN) == LOW) {
        if (low_since_ms == 0) {
            low_since_ms = millis();
        } else if (millis() - low_since_ms >= 20) {
            Serial.println("[PWR] Main 12V power loss detected! Saving odometer & hibernating...");

            // 1. Cut high-current LED frontlight immediately to conserve supercapacitor energy
            state.power_off = true;
            CityElFrontLight::update(state);

            // 2. Drain any final speedometer pulses & flush exact sub-tenth odometer millimeters
            //    + fallback settings to FRAM / NVS while supercapacitor rail voltage is still high
            if (!CityElDemo::isActive()) {
                if constexpr (SPEED_SOURCE == SpeedSource::HALL_SENSOR) {
                    CityElHallSpeedo::update(state);
                } else {
                    CityElFarDriver::update(state);
                }
            }
            CityElOdometer::flush();
            CityElSettings::flush();

            // 3. Start random R2-D2 power-down sound (D1..D5) concurrently with E-Paper refresh
            //    if enabled in Settings -> FX and uptime >= threshold
            if (state.shutdown_sound_enabled && (millis() >= POWER_DOWN_SOUND_MIN_UPTIME_MS)) {
                CityElAudio::playPowerDownSound(true);
            }

            // 4. Cancel queued redraws, lock display mutex (waits cleanly if Core 0 is mid-refresh),
            //    and draw the final Power-Off screen without releasing the mutex
            portENTER_CRITICAL(&display_mux);
            pending_redraw = false;
            portEXIT_CRITICAL(&display_mux);

            if (display_mutex != nullptr) {
                xSemaphoreTake(display_mutex, pdMS_TO_TICKS(3000));
            }

            renderDashboard(display, state, true);
            display.hibernate();
            digitalWrite(EPD_PWR_PIN, LOW);

            // 5. Ensure power-down sound finishes cleanly, then enter deep sleep
            CityElAudio::waitUntilIdle(1500);
            enterDeepSleepUntilPowerReturns();
        }
    } else {
        low_since_ms = 0;
    }
}

} // namespace

// ============================================================================
// SETUP & MAIN LOOP
// ============================================================================
void setup() {
    // 1. Check upstream 12V power-loss pin first to avoid draining supercap on transient brownout wakes
    pinMode(PWR_LOSS_PIN, INPUT_PULLUP);
    if (isPowerLostDebounced()) {
        enterDeepSleepUntilPowerReturns();
    }

    Serial.begin(SERIAL_BAUD_RATE);
    display_mutex = xSemaphoreCreateMutex();

    // 2. Initialize shared I2C bus before any I2C peripherals (RTC, FRAM, Harness Expander)
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN, I2C_CLOCK_HZ);
    Wire.setTimeOut(I2C_TIMEOUT_MS);

    // 3. Turn ON the CrowPanel E-Ink 3.3V power rail & initialize SPI display (792x272 SSD1683)
    pinMode(EPD_PWR_PIN, OUTPUT);
    digitalWrite(EPD_PWR_PIN, HIGH);
    delay(100);

    SPI.begin(EPD_SCK_PIN, -1, EPD_MOSI_PIN, -1);
    display.init(
        SERIAL_BAUD_RATE,
        true,
        2,
        false,
        SPI,
        SPISettings(EPD_SPI_CLOCK_HZ, MSBFIRST, SPI_MODE0)
    );
    display.setRotation(0);

    // 4. Initialize Vehicle Subsystems (load FRAM settings before speedometer startup log)
    CityElRTC::begin(car);
    CityElOdometer::begin(car);
    CityElAudio::begin(AUDIO_CLICK_VOLUME);
    CityElSettings::begin(car);
    display.epd2.setPartialMode(car.epd_partial_mode);
    Serial.printf("[EPD] Active partial driver mode: %s (SPI %lu MHz, idle powerOff %lu ms)\n",
                  (car.epd_partial_mode == EpdPartialMode::CUSTOM_FAST_LUT)
                      ? "B (CUSTOM_FAST_LUT + 0x1B temp)"
                      : "A (OTP_KEEPALIVE)",
                  static_cast<unsigned long>(EPD_SPI_CLOCK_HZ / 1000000UL),
                  static_cast<unsigned long>(EPD_IDLE_POWEROFF_MS));
    if constexpr (SPEED_SOURCE == SpeedSource::HALL_SENSOR) {
        CityElHallSpeedo::begin(car);
    } else {
        CityElFarDriver::begin(car);
    }
    CityElHarness::begin(car);
    CityElBMS::begin();
    CityElDemo::begin(car, false);

    // 5. Initialize Panel Front Lighting PWM & apply initial harness switch state
    CityElFrontLight::begin();
    CityElFrontLight::update(car);

    // 6. Draw initial screen with 1 clean Full Refresh, then launch non-blocking Core 0 display task
    renderDashboard(display, car, true);
    last_rendered_snapshot = car;
    has_rendered_snapshot = true;
    resetBlinkerLatchesLocked(car);
    last_full_refresh_ms = millis();

    xTaskCreatePinnedToCore(
        displayTask,
        "EpdRender",
        4096,
        nullptr,
        1,
        &display_task_handle,
        0
    );
}

void loop() {
    static bool prev_power_off = false;
    static bool prev_demo_active = false;
    static bool startup_sound_checked = false;
    static SettingsMode prev_settings_mode = SettingsMode::NONE;
    static uint16_t partial_redraw_count = 0;

    checkHardwarePowerLoss(car);

    // Delayed R2-D2 startup greeting (waits 2s after boot so transient ignition key-position
    // flicks do not trigger multiple startup sounds)
    if (!startup_sound_checked && millis() >= STARTUP_SOUND_DELAY_MS) {
        startup_sound_checked = true;
        if (!car.power_off && !CityElDemo::isActive() &&
            car.settings_mode == SettingsMode::NONE &&
            car.startup_sound_enabled &&
            digitalRead(PWR_LOSS_PIN) == HIGH) {
            CityElAudio::playStartupSound();
        }
    }

    bool needs_redraw = false;
    bool full_refresh = false;

    // --- 1. BENCH DEMO CONTROLS (Hold EXIT 1s to enter/exit) ---
    if (CityElDemo::update(car)) {
        needs_redraw = true;
    }

    bool demo_now = CityElDemo::isActive();
    if (demo_now != prev_demo_active) {
        prev_demo_active = demo_now;
        needs_redraw = true;
        full_refresh = true;
    }

    // --- 2. LIVE VEHICLE TELEMETRY (Suspended while Bench Demo is active) ---
    if (!demo_now) {
        if (CityElSettings::update(car)) {
            needs_redraw = true;
        }
        if (CityElRTC::update(car)) {
            needs_redraw = true;
        }
        if constexpr (SPEED_SOURCE == SpeedSource::HALL_SENSOR) {
            if (CityElHallSpeedo::update(car)) {
                needs_redraw = true;
            }
        } else {
            if (CityElFarDriver::update(car)) {
                needs_redraw = true;
            }
        }
        CityElOdometer::updateSaveOnStop(car);
        if (CityElBMS::update(car)) {
            needs_redraw = true;
        }
        if (CityElHarness::update(car)) {
            needs_redraw = true;
        }
    }

    if (car.settings_mode != prev_settings_mode) {
        bool entering_modal = (prev_settings_mode == SettingsMode::NONE &&
                               car.settings_mode != SettingsMode::NONE);
        bool closing_modal  = (prev_settings_mode != SettingsMode::NONE &&
                               car.settings_mode == SettingsMode::NONE);
        prev_settings_mode = car.settings_mode;
        needs_redraw = true;
        if (entering_modal || closing_modal) {
            full_refresh = true;
        }
    }

    // --- 3. IMMEDIATE AUDIO CLICKS, BLINKER PULSE LATCH & FRONT LIGHTING ---
    // Updated before E-Ink rendering so blinkers and lights respond with zero latency
    updateBlinkerLatches(car, demo_now);
    CityElAudio::updateTurnSignalClicks(car);
    CityElFrontLight::update(car);

    // --- 4. SMART NON-BLOCKING E-INK REFRESH ON CORE 0 ---
    if (car.power_off != prev_power_off) {
        prev_power_off = car.power_off;
        needs_redraw = true;
        full_refresh = true;
    }

    if (!car.power_off && partial_redraw_count >= EPD_PARTIALS_BEFORE_FULL) {
        uint32_t since_full_ms = millis() - last_full_refresh_ms;
        bool blinkers_idle = !hasActiveOrLatchedBlinkers(car);
        bool ui_idle       = blinkers_idle &&
                             (car.settings_mode == SettingsMode::NONE) &&
                             (car.clock_set_mode == ClockSetMode::NONE);
        bool clean_while_stopped = (car.speed_kmh == 0 && ui_idle &&
                                    since_full_ms >= EPD_FULL_REFRESH_INTERVAL_MS);
        bool safety_cap_driving  = (ui_idle &&
                                    since_full_ms >= EPD_MAX_DRIVING_PARTIAL_MS);
        if (clean_while_stopped || safety_cap_driving) {
            needs_redraw = true;
            full_refresh = true;
        }
    }

    if (needs_redraw) {
        if (full_refresh) {
            last_full_refresh_ms = millis();
            partial_redraw_count = 0;
        } else {
            partial_redraw_count++;
        }
        requestDashboardRedraw(car, full_refresh);
    }

    delay(10); // Small yield for background tasks
}
