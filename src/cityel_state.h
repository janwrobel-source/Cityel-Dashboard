#pragma once

#include <stdint.h>
#include "config.h"

enum class ClockSetMode : uint8_t {
    NONE = 0,
    HOURS = 1,
    MINUTES = 2
};

enum class SettingsMode : uint8_t {
    NONE = 0,
    BLINKER_SOUND = 1,
    EVENT_SOUNDS = 2,
    SOUND_VOLUME = 3,
    BRIGHTNESS = 4,
    SPEED_CALIB = 5,
    EPD_MODE = 6,
    ODOMETER = 7
};

struct CityElState {
    uint8_t      speed_kmh           = 0;
    uint32_t     odometer_km         = 0;
    uint8_t      odo_tenths          = 0;
    uint8_t      battery_soc         = 0;
    int16_t      current_amps        = 0;
    char         gear                = 'N';
    uint8_t      fan_level           = 0;
    uint8_t      heat_level          = 0;
    bool         turn_left           = false;
    bool         turn_right          = false;
    bool         hazard_lights       = false;
    bool         parking_lights      = false;
    bool         low_beam            = false;
    bool         high_beam           = false;
    bool         handbrake           = false;
    bool         brake_fluid_err     = false;
    bool         charger_conn        = false;
    bool         overheat_controller = false;  // FarDriver controller fault / overheat
    bool         overheat_bms        = false;  // JK-BMS battery / MOSFET overheat
    uint8_t      clock_hour          = 0;
    uint8_t      clock_min           = 0;
    ClockSetMode clock_set_mode      = ClockSetMode::NONE;
    SettingsMode settings_mode       = SettingsMode::NONE;
    BlinkerSound   blinker_sound             = DEFAULT_BLINKER_SOUND;
    bool           startup_sound_enabled     = DEFAULT_STARTUP_SOUND_ENABLED;
    bool           shutdown_sound_enabled    = DEFAULT_SHUTDOWN_SOUND_ENABLED;
    uint8_t        sound_volume_level        = DEFAULT_SOUND_VOLUME_LEVEL;
    uint8_t      frontlight_level          = DEFAULT_FRONT_LIGHT_LEVEL;
    uint16_t       speed_multiplier_permille = DEFAULT_SPEED_MULTIPLIER_PERMILLE; // 1000 = 1.000x
    EpdPartialMode epd_partial_mode          = DEFAULT_EPD_PARTIAL_MODE;
    bool           odo_edit_active           = false;
    uint8_t      odo_edit_digit      = 0; // 0..5 = whole km digits (100000..1), 6 = tenths (0.1 km)
    uint32_t     odo_edit_tenths     = 0; // 0 .. 9,999,999 (000000.0 .. 999999.9 km)
    bool         rtc_battery_low     = false; // DS3231 Oscillator Stop Flag (OSF) latched -> coin cell dead/missing
    bool         power_off           = false;

    constexpr bool isOverheated() const {
        return overheat_controller || overheat_bms;
    }
};

