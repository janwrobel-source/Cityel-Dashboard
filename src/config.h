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
    FARDRIVER_SIF, // FarDriver One-LIN / SIF telemetry on FARD_SIF_PIN
    HALL_SENSOR    // Wheel Hall-effect pulse sensor on HALL_SPEED_PIN (harness J3-3 / legacy J5)
};

#ifdef SPEED_SOURCE_SIF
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
    FALLING_EDGE, // Opto output pulls LOW when +12V-sourcing sensor conducts (or when grounding sensor releases)
    RISING_EDGE   // Opto output rises HIGH when NPN/600R-pullup Hall sensor grounds J3-3
};

// Wheel Hall-sensor parameters (used when SPEED_SOURCE == SpeedSource::HALL_SENSOR)
// Base roll-out circumference in mm; fine-tunable on-device via Settings -> SPEED multiplier (FRAM).
constexpr uint32_t        HALL_WHEEL_CIRCUMFERENCE_MM = 1420UL;    // ~90/90-12 CityEl tire (~1.42 m/rev base)
constexpr uint16_t        HALL_PULSES_PER_REV         = 4U;        // 4 magnets/pulses per full final-output-axle revolution
constexpr uint32_t        HALL_MIN_PULSE_US           = 700UL;     // 0.7 ms min active magnet dwell (rejects motor-PWM/EMI spikes)
constexpr uint32_t        HALL_MIN_GAP_US             = 3500UL;    // 3.5 ms min inactive gap (rejects trailing-edge PC817 slew bounce)
constexpr uint32_t        HALL_DEBOUNCE_US            = 10000UL;   // 10 ms min leading-edge period (~128 km/h single-interval cap)
constexpr uint32_t        HALL_STALE_TIMEOUT_US       = 1200000UL; // Zero speed after 1.2s without wheel pulses (<1.1 km/h nominal, <1.7 km/h at 144 deg gap)
constexpr float           HALL_MAX_GAP_RATIO          = 1.6f;      // Max uneven magnet spacing ratio (1.6x of 90 deg = up to 144 deg gap)
constexpr float           HALL_SPEED_EMA_TAU_MS       = 250.0f;    // 250 ms low-pass smoothing time constant
constexpr float           HALL_SPEED_HYSTERESIS_KMH   = 0.25f;     // +/-0.25 km/h integer boundary deadband to prevent digit chatter
constexpr HallTriggerEdge HALL_TRIGGER_EDGE           = HallTriggerEdge::RISING_EDGE;

// User-adjustable Speed & Odometer Multiplier stored in FRAM (permille: 1000 = 1.000x = 100.0%)
constexpr uint16_t        SPEED_MULTIPLIER_PERMILLE_MIN     = 250U;   // 0.250x (25.0%)
constexpr uint16_t        SPEED_MULTIPLIER_PERMILLE_MAX     = 2500U;  // 2.500x (250.0%)
constexpr uint16_t        SPEED_MULTIPLIER_PERMILLE_STEP    = 5U;     // 0.005x (0.5%) fine step
constexpr uint16_t        SPEED_MULTIPLIER_PERMILLE_FAST    = 25U;    // 0.025x (2.5%) accelerated hold step
constexpr uint16_t        DEFAULT_SPEED_MULTIPLIER_PERMILLE = 1000U;  // 1.000x (100.0%)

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
    C64_BLIP    = 1, // 1987 C64 SID pulse-wave boop/beep (#3)
    R2_WARBLE   = 2, // R2-D2 B2: Chatty 46 Hz FM warble-pip ("brrip-bup")
    R2_EXPRESS  = 3  // R2-D2 B4: Expressive pip-boop + playful 3rd-blink flair
};
constexpr uint8_t BLINKER_SOUND_COUNT = 4;

constexpr uint32_t     FRONT_LIGHT_PWM_HZ            = 5000;
constexpr uint8_t      FRONT_LIGHT_PWM_BITS          = 12;    // 12-bit PWM (0..4095) for ultra-fine night-driving steps
constexpr uint16_t     FRONT_LIGHT_DUTY_ON           = 2867;  // Default PWM duty (70% level) when vehicle lights are on
constexpr uint16_t     FRONT_LIGHT_DUTY_OFF          = 0;
constexpr uint8_t      FRONT_LIGHT_MAX_LEVEL         = 20;    // 0..20 (logarithmic night-vision steps + midrange/high)
constexpr uint8_t      DEFAULT_FRONT_LIGHT_LEVEL     = 17;    // Step 17/20 = 70% (PWM duty 2867 / 4095)
constexpr uint16_t     FRONT_LIGHT_LEVEL_DUTY[FRONT_LIGHT_MAX_LEVEL + 1] = {
    0,    //  0: OFF   (0.00%)
    4,    //  1: 0.1%  (0.10% - ultra-dim night-adapted glow, 48x dimmer than old step 1)
    10,   //  2: 0.25% (0.24%)
    20,   //  3: 0.5%  (0.49%)
    41,   //  4: 1%    (1.00%)
    82,   //  5: 2%    (2.00%)
    123,  //  6: 3%    (3.00%)
    205,  //  7: 5%    (5.01% - matches previous lowest step 12/255)
    287,  //  8: 7%    (7.01%)
    410,  //  9: 10%   (10.01%)
    573,  // 10: 14%   (13.99%)
    737,  // 11: 18%   (18.00%)
    983,  // 12: 24%   (24.00%)
    1229, // 13: 30%   (30.01%)
    1556, // 14: 38%   (38.00%)
    1966, // 15: 48%   (48.01%)
    2457, // 16: 60%   (60.00%)
    2867, // 17: 70%   (70.01% - default)
    3276, // 18: 80%   (80.00%)
    3686, // 19: 90%   (90.01%)
    4095  // 20: 100%  (100.00%)
};
constexpr const char * const FRONT_LIGHT_LEVEL_LABELS[FRONT_LIGHT_MAX_LEVEL + 1] = {
    "OFF (0%)",
    "0.1%",  "0.25%", "0.5%",  "1%",   "2%",
    "3%",    "5%",    "7%",    "10%",  "14%",
    "18%",   "24%",   "30%",   "38%",  "48%",
    "60%",   "70%",   "80%",   "90%",  "100%"
};

constexpr float        AUDIO_CLICK_VOLUME            = 1.0f;  // Base max volume (0.0 - 1.0) for mechanical relay click
constexpr float        AUDIO_EVENT_VOLUME            = 0.85f; // Base max volume (0.0 - 1.0) for C64 blip & power-down sounds
constexpr uint8_t      SOUND_VOLUME_MAX_LEVEL        = 10;    // 0..10 (0% MUTE .. 100% in 10% steps)
constexpr uint8_t      DEFAULT_SOUND_VOLUME_LEVEL    = 10;    // 100% default loudness
constexpr float        SOUND_VOLUME_LEVEL_SCALE[SOUND_VOLUME_MAX_LEVEL + 1] = {
    0.00f, //   0% (MUTE)
    0.05f, //  10%
    0.10f, //  20%
    0.17f, //  30%
    0.25f, //  40%
    0.35f, //  50%
    0.47f, //  60%
    0.60f, //  70%
    0.73f, //  80%
    0.86f, //  90%
    1.00f  // 100%
};
constexpr BlinkerSound DEFAULT_BLINKER_SOUND          = BlinkerSound::RELAY_CLICK;
constexpr bool         DEFAULT_STARTUP_SOUND_ENABLED  = true;    // Default ON (toggleable in Settings -> FX, stored in FRAM)
constexpr bool         DEFAULT_SHUTDOWN_SOUND_ENABLED = true;    // Default ON (toggleable in Settings -> FX, stored in FRAM)
constexpr bool         ENABLE_BLINKER_SOUND_BUTTON    = true;    // Enable MENU settings button
constexpr uint32_t     SETTINGS_MENU_TIMEOUT_MS       = 30000UL; // Auto-close settings popup after 30s idle
constexpr uint16_t     FRAM_ODO_SLOT_A_ADDR           = 0x0000;  // 16-byte OdoRecord v2 Slot A (0x0000..0x000F)
constexpr uint16_t     FRAM_ODO_SLOT_B_ADDR           = 0x0010;  // 16-byte OdoRecord v2 Slot B (0x0010..0x001F)
constexpr uint16_t     FRAM_SETTINGS_SLOT_A_ADDR      = 0x0040;  // 16-byte SettingsRecord Slot A (0x0040..0x004F)
constexpr uint16_t     FRAM_SETTINGS_SLOT_B_ADDR      = 0x0050;  // 16-byte SettingsRecord Slot B (0x0050..0x005F)
constexpr uint32_t     STARTUP_SOUND_DELAY_MS         = 2000UL;  // Delay R2-D2 startup sound by 2s to ignore transient key-position flicks
constexpr uint32_t     POWER_DOWN_SOUND_MIN_UPTIME_MS = 30000UL; // Skip R2-D2 power-down sound on brief key-flicks (<30s)

// --- 7. E-Paper Partial Refresh Driver Mode, Scheduling & Bench Demo ---
// Both partial-refresh driver strategies are compiled in and switchable live in Settings -> EINK (saved in FRAM).
// EPD_PARTIAL_DRIVER_MODE selects the factory-default mode before any preference is saved:
//   EPD_PARTIAL_MODE_OTP_KEEPALIVE   (1) - SSD1683 factory temperature-compensated OTP partial LUT
//                                          with HV charge-pump keep-alive during active bursts.
//   EPD_PARTIAL_MODE_CUSTOM_FAST_LUT (2) - Custom temperature-compensated 227-byte fast differential
//                                          RAM LUT using the in-panel SSD1683 0x1B thermometer
//                                          (with automatic DS3231 fallback & <3 C cold-OTP protection).
#define EPD_PARTIAL_MODE_OTP_KEEPALIVE   1
#define EPD_PARTIAL_MODE_CUSTOM_FAST_LUT 2

#ifndef EPD_PARTIAL_DRIVER_MODE
#define EPD_PARTIAL_DRIVER_MODE EPD_PARTIAL_MODE_OTP_KEEPALIVE
#endif

#if (EPD_PARTIAL_DRIVER_MODE != EPD_PARTIAL_MODE_OTP_KEEPALIVE) && \
    (EPD_PARTIAL_DRIVER_MODE != EPD_PARTIAL_MODE_CUSTOM_FAST_LUT)
#error "EPD_PARTIAL_DRIVER_MODE must be EPD_PARTIAL_MODE_OTP_KEEPALIVE (1) or EPD_PARTIAL_MODE_CUSTOM_FAST_LUT (2)"
#endif

enum class EpdPartialMode : uint8_t {
    OTP_KEEPALIVE   = EPD_PARTIAL_MODE_OTP_KEEPALIVE,
    CUSTOM_FAST_LUT = EPD_PARTIAL_MODE_CUSTOM_FAST_LUT
};

constexpr EpdPartialMode DEFAULT_EPD_PARTIAL_MODE =
    (EPD_PARTIAL_DRIVER_MODE == EPD_PARTIAL_MODE_CUSTOM_FAST_LUT)
        ? EpdPartialMode::CUSTOM_FAST_LUT
        : EpdPartialMode::OTP_KEEPALIVE;

constexpr uint32_t EPD_SPI_CLOCK_HZ             = 16000000UL; // 16 MHz SPI write clock (4x faster than GxEPD2 4 MHz default; SSD1683 max is 20 MHz)
constexpr uint32_t EPD_IDLE_POWEROFF_MS         = 1500UL;     // Auto-call display.powerOff() 1.5s after blinking/updates stop
constexpr uint32_t EPD_TEMP_POLL_INTERVAL_MS    = 30000UL;    // Panel thermometer re-sample interval for Option 2 (30s)
constexpr float    EPD_CUSTOM_LUT_MIN_TEMP_C    = 3.0f;       // Below +3 C, Option 2 falls back to factory multi-phase cold OTP LUT
constexpr uint32_t EPD_COALESCE_IDLE_MS         = 20UL;       // Coalesce skewed optocoupler bits (e.g. Hazard + L + R) before starting refresh
constexpr uint32_t BLINKER_LATCH_EXPIRY_MS      = 900UL;      // Guarantee short blinker pulses render on E-Paper without stale post-cancel flashes
constexpr uint32_t BLINKER_QUIET_HOLDOFF_MS     = 1200UL;     // Keep periodic full refreshes deferred across OFF valleys while blinkers are running
constexpr uint32_t EPD_FULL_REFRESH_INTERVAL_MS = 60000UL;    // Clean ghosting after >=60s once stationary (deferred while blinkers are active)
constexpr uint32_t EPD_MAX_DRIVING_PARTIAL_MS   = 300000UL;   // Safety cap (5 min) during continuous driving
constexpr uint16_t EPD_PARTIALS_BEFORE_FULL     = 1;          // Require >=1 partial update before full refresh
constexpr bool     ENABLE_BENCH_DEMO_BUTTONS    = true;
constexpr uint32_t DEMO_ACTIVATE_HOLD_MS        = 1000UL;     // Hold EXIT for 1s to enter/exit bench demo mode
