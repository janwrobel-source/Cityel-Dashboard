#pragma once

#include <stdint.h>

// --- 1. Serial & Diagnostic Logging ---
constexpr uint32_t SERIAL_BAUD_RATE     = 115200;
constexpr bool     HARNESS_DEBUG_SERIAL = true;
constexpr bool     SIF_DEBUG_SERIAL     = true;
constexpr bool     HALL_DEBUG_SERIAL    = true;
constexpr bool     JKBMS_DEBUG_SERIAL   = true;

// --- 2. I2C Bus Timing & Recovery ---
constexpr uint32_t I2C_CLOCK_HZ         = 100000;
constexpr uint16_t I2C_TIMEOUT_MS       = 20;
constexpr uint32_t EXPANDER_RETRY_MS    = 3000UL; // Auto-recovery probe interval if expander is offline

// --- 3. Harness I2C IO Expander ---
enum class ExpanderType : uint8_t {
    PCF8575,
    TCA9555,
    MCP23017
};

constexpr ExpanderType EXPANDER_TYPE    = ExpanderType::PCF8575;

// --- 4. Speedometer Source (FarDriver One-LIN / SIF vs. Wheel Hall Sensor) & Odometer ---
enum class SpeedSource : uint8_t {
    FARDRIVER_SIF, // FarDriver One-LIN / SIF telemetry on FARD_SIF_PIN (J5)
    HALL_SENSOR    // Wheel Hall-effect pulse sensor on FARD_SIF_PIN (J5)
};

#ifndef SPEED_SOURCE_HALL
constexpr SpeedSource SPEED_SOURCE = SpeedSource::FARDRIVER_SIF;
#else
constexpr SpeedSource SPEED_SOURCE = SpeedSource::HALL_SENSOR;
#endif

// FarDriver SIF parameters (used when SPEED_SOURCE == SpeedSource::FARDRIVER_SIF)
constexpr bool     SIF_INVERTED_BY_OPTO = true;
constexpr float    FARD_SPEED_DIVISOR   = 1.0f;
// Default: Byte 2, Bit 6 (0x40 = Park / Charge Lock on DKD/Protocol 21)
constexpr uint8_t  FARD_CHARGER_BYTE    = 2;
constexpr uint8_t  FARD_CHARGER_MASK    = 0x40;
constexpr uint32_t SIF_STALE_TIMEOUT_US = 1200000UL; // Zero speed after 1.2s without SIF packets
constexpr uint32_t FARD_UART_BAUD       = 19200;     // FarDriver isolated UART2 baud rate

enum class HallTriggerEdge : uint8_t {
    FALLING_EDGE, // Opto output pulls LOW when Hall sensor conducts
    RISING_EDGE   // Opto output returns HIGH when magnet leaves
};

// Wheel Hall-sensor parameters (used when SPEED_SOURCE == SpeedSource::HALL_SENSOR)
// Measure exact roll-out circumference in mm with tire inflated to riding pressure.
constexpr uint32_t        HALL_WHEEL_CIRCUMFERENCE_MM = 1420UL;    // ~90/90-12 CityEl tire (~1.42 m/rev)
constexpr uint16_t        HALL_PULSES_PER_REV         = 1U;        // Magnets/pulses per full wheel revolution
constexpr uint32_t        HALL_DEBOUNCE_US            = 2000UL;    // 2 ms noise/bounce blanking (up to 500 Hz)
constexpr uint32_t        HALL_STALE_TIMEOUT_US       = 2500000UL; // Zero speed after 2.5s without wheel pulses
constexpr HallTriggerEdge HALL_TRIGGER_EDGE           = HallTriggerEdge::FALLING_EDGE;

// --- 5. JK-BMS Interface & Thermal Limits ---
// Select JK-BMS physical interface: false = RS485 UART, true = TWAI CAN (250 kbps)
#ifndef JKBMS_USE_CAN
#define JKBMS_USE_CAN false
#endif

constexpr int8_t   LIMIT_BATT_TEMP_C    = 50;
constexpr int8_t   LIMIT_BMS_MOS_C      = 80;
constexpr uint32_t JKBMS_STALE_MS       = 3000UL; // Zero current display if BMS goes silent for 3s

// --- 6. Panel Front Lighting (PWM), Audio Effects & User Settings ---
enum class BlinkerSound : uint8_t {
    RELAY_CLICK = 0, // Classic mechanical relay tick/tock
    C64_BLIP    = 1  // 1987 C64 SID pulse-wave boop/beep (#3)
};

constexpr uint32_t     FRONT_LIGHT_PWM_HZ            = 5000;
constexpr uint8_t      FRONT_LIGHT_PWM_BITS          = 8;
constexpr uint8_t      FRONT_LIGHT_DUTY_ON           = 160;   // Default PWM duty (70% level) when vehicle lights are on
constexpr uint8_t      FRONT_LIGHT_DUTY_OFF          = 0;
constexpr uint8_t      FRONT_LIGHT_MAX_LEVEL         = 10;    // 0..10 (0%..100% in 10% steps)
constexpr uint8_t      DEFAULT_FRONT_LIGHT_LEVEL     = 7;     // 70% -> PWM duty 160
constexpr uint8_t      FRONT_LIGHT_LEVEL_DUTY[FRONT_LIGHT_MAX_LEVEL + 1] = {
    0,   //   0% (OFF)
    12,  //  10%
    26,  //  20%
    44,  //  30%
    66,  //  40%
    94,  //  50%
    126, //  60%
    160, //  70% (default)
    196, //  80%
    226, //  90%
    255  // 100%
};

constexpr float        AUDIO_CLICK_VOLUME            = 1.0f;  // Volume (0.0 - 1.0) for mechanical relay click
constexpr float        AUDIO_EVENT_VOLUME            = 0.85f; // Volume (0.0 - 1.0) for C64 blip & power-down sounds
constexpr BlinkerSound DEFAULT_BLINKER_SOUND         = BlinkerSound::RELAY_CLICK;
constexpr bool         ENABLE_BLINKER_SOUND_BUTTON   = true;  // Enable MENU settings button (Sound & LED Brightness)
constexpr uint32_t     SETTINGS_MENU_TIMEOUT_MS      = 10000UL; // Auto-close settings popup after 10s idle
constexpr uint16_t     FRAM_SETTINGS_SLOT_A_ADDR     = 0x0040;  // 16-byte SettingsRecord Slot A (odometer uses 0x0000..0x000F)
constexpr uint16_t     FRAM_SETTINGS_SLOT_B_ADDR     = 0x0050;  // 16-byte SettingsRecord Slot B
constexpr bool         ENABLE_POWER_DOWN_SOUND       = true;  // Play random shutdown sound (#9 or #13) on power-off
constexpr uint32_t     POWER_DOWN_SOUND_MIN_UPTIME_MS = 30000UL; // Skip power-down sound on brief key-flicks (<30s)

// --- 7. E-Paper Refresh Scheduling & Bench Demo ---
constexpr uint32_t EPD_FULL_REFRESH_INTERVAL_MS = 60000UL;  // Clean ghosting after >=60s once stationary
constexpr uint32_t EPD_MAX_DRIVING_PARTIAL_MS   = 300000UL; // Safety cap (5 min) during continuous driving
constexpr uint16_t EPD_PARTIALS_BEFORE_FULL     = 1;        // Require >=1 partial update before full refresh
constexpr bool     ENABLE_BENCH_DEMO_BUTTONS    = true;
constexpr uint32_t DEMO_ACTIVATE_HOLD_MS        = 1000UL;   // Hold EXIT for 1s to enter/exit bench demo mode
