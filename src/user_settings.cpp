#include "user_settings.h"
#include "button_input.h"
#include "config.h"
#include "odometer.h"
#include "pins.h"
#include "sound_clicks.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_rom_crc.h>
#include <stddef.h>
#include <string.h>

namespace {

constexpr uint16_t SETTINGS_MAGIC         = 0xCE51U; // "CityEl Settings"
constexpr uint8_t  SETTINGS_VERSION_V1    = 1U;      // Sound + 10-step Brightness
constexpr uint8_t  SETTINGS_VERSION_V2    = 2U;      // Sound + 10-step Brightness + Volume
constexpr uint8_t  SETTINGS_VERSION_V3    = 3U;      // Sound + 20-step Granular Brightness + Volume
constexpr uint8_t  SETTINGS_VERSION_V4    = 4U;      // + Speed Multiplier (permille, 0.250x..2.500x)
constexpr uint8_t  SETTINGS_VERSION_V5    = 5U;      // + E-Paper Partial Mode A/B
constexpr uint8_t  SETTINGS_VERSION       = 6U;      // + 4 Blinker Sounds (B2/B4) & Startup/Shutdown Sound Toggles
constexpr uint32_t SPEED_FAST_HOLD_MS     = 1500UL;  // Accelerate to 0.025x steps after 1.5s continuous hold
constexpr uint32_t ODO_DIGIT_WEIGHT[7] = {
    1000000UL, // digit 0: 100,000 km
    100000UL,  // digit 1:  10,000 km
    10000UL,   // digit 2:   1,000 km
    1000UL,    // digit 3:     100 km
    100UL,     // digit 4:      10 km
    10UL,      // digit 5:       1 km
    1UL        // digit 6:     0.1 km
};

struct SettingsRecord {
    uint16_t magic;
    uint8_t  version;
    uint8_t  sound_and_epd; // [2:0]=BlinkerSound, [5:4]=EpdPartialMode, [6]=StartupOn, [7]=ShutdownOn
    uint8_t  frontlight_level;
    uint8_t  sound_volume_level;
    uint16_t speed_multiplier_permille;
    uint32_t sequence;
    uint32_t crc;
};

static_assert(sizeof(SettingsRecord) == 16, "SettingsRecord must be 16 bytes");
static_assert(FRAM_SETTINGS_SLOT_A_ADDR >= 0x0010,
              "Settings FRAM slots must not overlap odometer slots (0x0000..0x000F)");
static_assert(FRAM_SETTINGS_SLOT_B_ADDR >= FRAM_SETTINGS_SLOT_A_ADDR + sizeof(SettingsRecord),
              "Settings FRAM Slot B must not overlap Slot A");

bool fram_online = false;
bool nvs_dirty = false;
Preferences settings_prefs;

BlinkerSound saved_blinker_sound             = DEFAULT_BLINKER_SOUND;
bool saved_startup_sound_enabled             = DEFAULT_STARTUP_SOUND_ENABLED;
bool saved_shutdown_sound_enabled            = DEFAULT_SHUTDOWN_SOUND_ENABLED;
uint8_t saved_sound_volume_level             = DEFAULT_SOUND_VOLUME_LEVEL;
uint8_t saved_frontlight_level               = DEFAULT_FRONT_LIGHT_LEVEL;
uint16_t saved_speed_multiplier_permille     = DEFAULT_SPEED_MULTIPLIER_PERMILLE;
EpdPartialMode saved_epd_partial_mode        = DEFAULT_EPD_PARTIAL_MODE;
uint32_t current_sequence                    = 0;
uint32_t last_menu_activity_ms               = 0;
uint32_t speed_hold_since_ms                 = 0;

uint32_t calcRecordCrc(const SettingsRecord &rec) {
    uint32_t crc = esp_rom_crc32_le(
        0x53455431UL,
        reinterpret_cast<const uint8_t *>(&rec),
        offsetof(SettingsRecord, crc)
    );
    return (crc == 0) ? 1UL : crc;
}

bool isValidRecord(const SettingsRecord &rec) {
    return (rec.magic == SETTINGS_MAGIC) &&
           (rec.version >= SETTINGS_VERSION_V1 && rec.version <= SETTINGS_VERSION) &&
           (rec.crc != 0) &&
           (rec.crc == calcRecordCrc(rec));
}

BlinkerSound sanitizeBlinkerSound(uint8_t raw) {
    uint8_t code = static_cast<uint8_t>(raw & 0x07U);
    return (code < BLINKER_SOUND_COUNT)
         ? static_cast<BlinkerSound>(code)
         : DEFAULT_BLINKER_SOUND;
}

EpdPartialMode sanitizeEpdPartialMode(uint8_t raw) {
    if (raw == static_cast<uint8_t>(EpdPartialMode::CUSTOM_FAST_LUT)) {
        return EpdPartialMode::CUSTOM_FAST_LUT;
    }
    if (raw == static_cast<uint8_t>(EpdPartialMode::OTP_KEEPALIVE)) {
        return EpdPartialMode::OTP_KEEPALIVE;
    }
    return DEFAULT_EPD_PARTIAL_MODE;
}

EpdPartialMode extractEpdPartialMode(const SettingsRecord &rec) {
    if (rec.version < SETTINGS_VERSION_V5) {
        return DEFAULT_EPD_PARTIAL_MODE;
    }
    return sanitizeEpdPartialMode(static_cast<uint8_t>((rec.sound_and_epd >> 4) & 0x03U));
}

bool extractStartupSoundEnabled(const SettingsRecord &rec) {
    if (rec.version < SETTINGS_VERSION) {
        return DEFAULT_STARTUP_SOUND_ENABLED;
    }
    return (rec.sound_and_epd & 0x40U) != 0;
}

bool extractShutdownSoundEnabled(const SettingsRecord &rec) {
    if (rec.version < SETTINGS_VERSION) {
        return DEFAULT_SHUTDOWN_SOUND_ENABLED;
    }
    return (rec.sound_and_epd & 0x80U) != 0;
}

uint8_t sanitizeVolumeLevel(uint8_t raw) {
    return (raw <= SOUND_VOLUME_MAX_LEVEL) ? raw : DEFAULT_SOUND_VOLUME_LEVEL;
}

uint8_t extractVolumeLevel(const SettingsRecord &rec) {
    if (rec.version < SETTINGS_VERSION_V2) {
        return DEFAULT_SOUND_VOLUME_LEVEL;
    }
    return sanitizeVolumeLevel(rec.sound_volume_level);
}

uint8_t sanitizeBrightnessLevel(uint8_t raw) {
    return (raw <= FRONT_LIGHT_MAX_LEVEL) ? raw : DEFAULT_FRONT_LIGHT_LEVEL;
}

uint8_t extractBrightnessLevel(const SettingsRecord &rec) {
    if (rec.version < SETTINGS_VERSION_V3) {
        // Map legacy 0..10 brightness steps to closest PWM duties on the 0..20 curve
        constexpr uint8_t V2_TO_V3_MAP[11] = {
            0, 7, 9, 11, 12, 14, 15, 17, 18, 19, 20
        };
        return (rec.frontlight_level <= 10) ? V2_TO_V3_MAP[rec.frontlight_level] : DEFAULT_FRONT_LIGHT_LEVEL;
    }
    return sanitizeBrightnessLevel(rec.frontlight_level);
}

uint16_t sanitizeSpeedMultiplierPermille(uint16_t raw) {
    if (raw < SPEED_MULTIPLIER_PERMILLE_MIN || raw > SPEED_MULTIPLIER_PERMILLE_MAX) {
        return DEFAULT_SPEED_MULTIPLIER_PERMILLE;
    }
    uint16_t snapped = static_cast<uint16_t>(
        ((raw + (SPEED_MULTIPLIER_PERMILLE_STEP / 2U)) / SPEED_MULTIPLIER_PERMILLE_STEP) *
        SPEED_MULTIPLIER_PERMILLE_STEP
    );
    return constrain(snapped, SPEED_MULTIPLIER_PERMILLE_MIN, SPEED_MULTIPLIER_PERMILLE_MAX);
}

uint16_t extractSpeedMultiplierPermille(const SettingsRecord &rec) {
    if (rec.version < SETTINGS_VERSION_V4) {
        return DEFAULT_SPEED_MULTIPLIER_PERMILLE;
    }
    return sanitizeSpeedMultiplierPermille(rec.speed_multiplier_permille);
}

SettingsRecord buildRecord(BlinkerSound sound, bool startup_on, bool shutdown_on,
                           uint8_t volume_level, uint8_t light_level,
                           uint16_t speed_mult_permille, EpdPartialMode epd_mode, uint32_t seq) {
    SettingsRecord rec = {};
    rec.magic                     = SETTINGS_MAGIC;
    rec.version                   = SETTINGS_VERSION;
    rec.sound_and_epd             = static_cast<uint8_t>(
        (shutdown_on ? 0x80U : 0x00U) |
        (startup_on  ? 0x40U : 0x00U) |
        ((static_cast<uint8_t>(epd_mode) & 0x03U) << 4) |
        (static_cast<uint8_t>(sound) & 0x07U)
    );
    rec.frontlight_level          = sanitizeBrightnessLevel(light_level);
    rec.sound_volume_level        = sanitizeVolumeLevel(volume_level);
    rec.speed_multiplier_permille = sanitizeSpeedMultiplierPermille(speed_mult_permille);
    rec.sequence                  = seq;
    rec.crc                       = calcRecordCrc(rec);
    return rec;
}

bool readFramRecord(uint16_t addr, SettingsRecord &out) {
    Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
    Wire.write(static_cast<uint8_t>(addr >> 8));
    Wire.write(static_cast<uint8_t>(addr & 0xFF));
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(static_cast<uint8_t>(ODO_FRAM_I2C_ADDR),
                         static_cast<uint8_t>(sizeof(SettingsRecord))) != sizeof(SettingsRecord)) {
        return false;
    }
    uint8_t *dst = reinterpret_cast<uint8_t *>(&out);
    for (size_t i = 0; i < sizeof(SettingsRecord); i++) {
        dst[i] = Wire.read();
    }
    return true;
}

bool writeFramRecord(uint16_t addr, const SettingsRecord &rec) {
    for (uint8_t attempt = 0; attempt < 2; attempt++) {
        Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
        Wire.write(static_cast<uint8_t>(addr >> 8));
        Wire.write(static_cast<uint8_t>(addr & 0xFF));
        Wire.write(reinterpret_cast<const uint8_t *>(&rec), sizeof(SettingsRecord));
        if (Wire.endTransmission() == 0) return true;
    }
    return false;
}

void writeRecordToStorage(const SettingsRecord &rec) {
    bool saved_ok = false;

    if (fram_online) {
        bool okA = writeFramRecord(FRAM_SETTINGS_SLOT_A_ADDR, rec);
        bool okB = writeFramRecord(FRAM_SETTINGS_SLOT_B_ADDR, rec);
        saved_ok = okA || okB;
        if (!saved_ok) {
            Serial.println("[CFG] WARNING: FRAM settings write failed on both slots!");
        }
    } else {
        size_t wA = settings_prefs.putBytes("slotA", &rec, sizeof(SettingsRecord));
        size_t wB = settings_prefs.putBytes("slotB", &rec, sizeof(SettingsRecord));
        saved_ok = (wA == sizeof(SettingsRecord)) || (wB == sizeof(SettingsRecord));
        if (saved_ok) {
            nvs_dirty = false;
        }
    }

    if (saved_ok) {
        uint8_t lvl = sanitizeBrightnessLevel(rec.frontlight_level);
        uint16_t spd_pm = sanitizeSpeedMultiplierPermille(rec.speed_multiplier_permille);
        BlinkerSound snd = sanitizeBlinkerSound(rec.sound_and_epd);
        EpdPartialMode epd = extractEpdPartialMode(rec);
        bool start_on = extractStartupSoundEnabled(rec);
        bool shut_on  = extractShutdownSoundEnabled(rec);
        Serial.printf("[CFG] Saved settings (%s): sound=%s, start=%s, shut=%s, vol=%u%%, brightness=%s (step %u/%u), speed=%u.%03ux, epd=%s (seq=%lu)\n",
                      fram_online ? "FRAM" : "NVS",
                      CityElAudio::blinkerSoundName(snd),
                      start_on ? "ON" : "OFF",
                      shut_on  ? "ON" : "OFF",
                      static_cast<unsigned>(rec.sound_volume_level * 10U),
                      FRONT_LIGHT_LEVEL_LABELS[lvl],
                      static_cast<unsigned>(lvl),
                      static_cast<unsigned>(FRONT_LIGHT_MAX_LEVEL),
                      static_cast<unsigned>(spd_pm / 1000U),
                      static_cast<unsigned>(spd_pm % 1000U),
                      epd == EpdPartialMode::CUSTOM_FAST_LUT ? "FAST_LUT" : "OTP_KEEPALIVE",
                      static_cast<unsigned long>(rec.sequence));
    }
}

void persistCurrentSettings(bool immediate_even_if_nvs) {
    current_sequence++;
    if (fram_online || immediate_even_if_nvs) {
        SettingsRecord rec = buildRecord(
            saved_blinker_sound, saved_startup_sound_enabled, saved_shutdown_sound_enabled,
            saved_sound_volume_level, saved_frontlight_level,
            saved_speed_multiplier_permille, saved_epd_partial_mode, current_sequence);
        writeRecordToStorage(rec);
    } else {
        // Defer flash writes until settings popup closes (or power-loss flush) to avoid NVS wear on key repeat
        nvs_dirty = true;
    }
}

} // namespace

namespace CityElSettings {

void syncToState(CityElState &car) {
    car.blinker_sound             = saved_blinker_sound;
    car.startup_sound_enabled     = saved_startup_sound_enabled;
    car.shutdown_sound_enabled    = saved_shutdown_sound_enabled;
    car.sound_volume_level        = saved_sound_volume_level;
    car.frontlight_level          = saved_frontlight_level;
    car.speed_multiplier_permille = saved_speed_multiplier_permille;
    car.epd_partial_mode          = saved_epd_partial_mode;
    CityElAudio::setBlinkerSound(saved_blinker_sound);
    CityElAudio::setVolumeLevel(saved_sound_volume_level);
}

void begin(CityElState &car) {
    if (ENABLE_BLINKER_SOUND_BUTTON) {
        pinMode(BTN_MENU_PIN, INPUT_PULLUP);
    }

    Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
    fram_online = (Wire.endTransmission() == 0);

    SettingsRecord slotA = {};
    SettingsRecord slotB = {};

    if (fram_online) {
        readFramRecord(FRAM_SETTINGS_SLOT_A_ADDR, slotA);
        readFramRecord(FRAM_SETTINGS_SLOT_B_ADDR, slotB);
    } else {
        settings_prefs.begin("cityel_cfg", false);
        settings_prefs.getBytes("slotA", &slotA, sizeof(SettingsRecord));
        settings_prefs.getBytes("slotB", &slotB, sizeof(SettingsRecord));
    }

    bool validA = isValidRecord(slotA);
    bool validB = isValidRecord(slotB);

    if (validA && validB) {
        const SettingsRecord &winner =
            (static_cast<int32_t>(slotA.sequence - slotB.sequence) >= 0) ? slotA : slotB;
        saved_blinker_sound             = sanitizeBlinkerSound(winner.sound_and_epd);
        saved_startup_sound_enabled     = extractStartupSoundEnabled(winner);
        saved_shutdown_sound_enabled    = extractShutdownSoundEnabled(winner);
        saved_sound_volume_level        = extractVolumeLevel(winner);
        saved_frontlight_level          = extractBrightnessLevel(winner);
        saved_speed_multiplier_permille = extractSpeedMultiplierPermille(winner);
        saved_epd_partial_mode          = extractEpdPartialMode(winner);
        current_sequence                = winner.sequence;

        if (memcmp(&slotA, &slotB, sizeof(SettingsRecord)) != 0 || winner.version != SETTINGS_VERSION) {
            SettingsRecord repaired = buildRecord(
                saved_blinker_sound, saved_startup_sound_enabled, saved_shutdown_sound_enabled,
                saved_sound_volume_level, saved_frontlight_level,
                saved_speed_multiplier_permille, saved_epd_partial_mode, current_sequence);
            writeRecordToStorage(repaired);
        }
    } else if (validA) {
        saved_blinker_sound             = sanitizeBlinkerSound(slotA.sound_and_epd);
        saved_startup_sound_enabled     = extractStartupSoundEnabled(slotA);
        saved_shutdown_sound_enabled    = extractShutdownSoundEnabled(slotA);
        saved_sound_volume_level        = extractVolumeLevel(slotA);
        saved_frontlight_level          = extractBrightnessLevel(slotA);
        saved_speed_multiplier_permille = extractSpeedMultiplierPermille(slotA);
        saved_epd_partial_mode          = extractEpdPartialMode(slotA);
        current_sequence                = slotA.sequence;
        writeRecordToStorage(buildRecord(
            saved_blinker_sound, saved_startup_sound_enabled, saved_shutdown_sound_enabled,
            saved_sound_volume_level, saved_frontlight_level,
            saved_speed_multiplier_permille, saved_epd_partial_mode, current_sequence));
    } else if (validB) {
        saved_blinker_sound             = sanitizeBlinkerSound(slotB.sound_and_epd);
        saved_startup_sound_enabled     = extractStartupSoundEnabled(slotB);
        saved_shutdown_sound_enabled    = extractShutdownSoundEnabled(slotB);
        saved_sound_volume_level        = extractVolumeLevel(slotB);
        saved_frontlight_level          = extractBrightnessLevel(slotB);
        saved_speed_multiplier_permille = extractSpeedMultiplierPermille(slotB);
        saved_epd_partial_mode          = extractEpdPartialMode(slotB);
        current_sequence                = slotB.sequence;
        writeRecordToStorage(buildRecord(
            saved_blinker_sound, saved_startup_sound_enabled, saved_shutdown_sound_enabled,
            saved_sound_volume_level, saved_frontlight_level,
            saved_speed_multiplier_permille, saved_epd_partial_mode, current_sequence));
    } else {
        saved_blinker_sound             = DEFAULT_BLINKER_SOUND;
        saved_startup_sound_enabled     = DEFAULT_STARTUP_SOUND_ENABLED;
        saved_shutdown_sound_enabled    = DEFAULT_SHUTDOWN_SOUND_ENABLED;
        saved_sound_volume_level        = DEFAULT_SOUND_VOLUME_LEVEL;
        saved_frontlight_level          = DEFAULT_FRONT_LIGHT_LEVEL;
        saved_speed_multiplier_permille = DEFAULT_SPEED_MULTIPLIER_PERMILLE;
        saved_epd_partial_mode          = DEFAULT_EPD_PARTIAL_MODE;
        current_sequence                = 1;
        writeRecordToStorage(buildRecord(
            saved_blinker_sound, saved_startup_sound_enabled, saved_shutdown_sound_enabled,
            saved_sound_volume_level, saved_frontlight_level,
            saved_speed_multiplier_permille, saved_epd_partial_mode, current_sequence));
    }

    car.settings_mode = SettingsMode::NONE;
    syncToState(car);
    Serial.printf("[CFG] Initialized (%s): sound=%s, start=%s, shut=%s, vol=%u%%, brightness=%s (step %u/%u), speed=%u.%03ux, epd=%s\n",
                  fram_online ? "FRAM" : "NVS",
                  CityElAudio::blinkerSoundName(saved_blinker_sound),
                  saved_startup_sound_enabled  ? "ON" : "OFF",
                  saved_shutdown_sound_enabled ? "ON" : "OFF",
                  static_cast<unsigned>(saved_sound_volume_level * 10U),
                  FRONT_LIGHT_LEVEL_LABELS[saved_frontlight_level],
                  static_cast<unsigned>(saved_frontlight_level),
                  static_cast<unsigned>(FRONT_LIGHT_MAX_LEVEL),
                  static_cast<unsigned>(saved_speed_multiplier_permille / 1000U),
                  static_cast<unsigned>(saved_speed_multiplier_permille % 1000U),
                  saved_epd_partial_mode == EpdPartialMode::CUSTOM_FAST_LUT ? "FAST_LUT" : "OTP_KEEPALIVE");
}

void close(CityElState &car) {
    car.settings_mode   = SettingsMode::NONE;
    car.odo_edit_active = false;
    car.odo_edit_digit  = 0;
    speed_hold_since_ms = 0;
    flush();
}

void flush() {
    if (!fram_online && nvs_dirty) {
        SettingsRecord rec = buildRecord(
            saved_blinker_sound, saved_startup_sound_enabled, saved_shutdown_sound_enabled,
            saved_sound_volume_level, saved_frontlight_level,
            saved_speed_multiplier_permille, saved_epd_partial_mode, current_sequence);
        writeRecordToStorage(rec);
    }
}

bool update(CityElState &car) {
    if (!ENABLE_BLINKER_SOUND_BUTTON) return false;

    uint32_t now = millis();
    bool changed = false;

    // 1. MENU button cycles: NONE -> BLINKER_SOUND -> EVENT_SOUNDS -> SOUND_VOLUME -> BRIGHTNESS -> SPEED_CALIB -> EPD_MODE -> ODOMETER -> NONE
    //    (If pressed mid-edit on ODOMETER, cancels unsaved digit edits and closes cleanly)
    if (CityElButtons::pressed(BTN_MENU_PIN, 0, 0)) {
        if (car.clock_set_mode != ClockSetMode::NONE) {
            car.clock_set_mode = ClockSetMode::NONE;
        }

        if (car.settings_mode == SettingsMode::NONE) {
            car.settings_mode = SettingsMode::BLINKER_SOUND;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::BLINKER_SOUND) {
            car.settings_mode = SettingsMode::EVENT_SOUNDS;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::EVENT_SOUNDS) {
            car.settings_mode = SettingsMode::SOUND_VOLUME;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::SOUND_VOLUME) {
            car.settings_mode = SettingsMode::BRIGHTNESS;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::BRIGHTNESS) {
            car.settings_mode   = SettingsMode::SPEED_CALIB;
            speed_hold_since_ms = 0;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::SPEED_CALIB) {
            car.settings_mode   = SettingsMode::EPD_MODE;
            speed_hold_since_ms = 0;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::EPD_MODE) {
            car.settings_mode   = SettingsMode::ODOMETER;
            car.odo_edit_active = false;
            car.odo_edit_digit  = 0;
            car.odo_edit_tenths = ((car.odometer_km % 1000000UL) * 10UL) + (car.odo_tenths % 10U);
            speed_hold_since_ms = 0;
            last_menu_activity_ms = now;
        } else {
            close(car);
        }
        return true;
    }

    if (car.settings_mode == SettingsMode::NONE) {
        return false;
    }

    // 2. Any key press/hold resets the unified settings inactivity timeout
    if (digitalRead(BTN_MENU_PIN) == LOW ||
        digitalRead(BTN_CONF_PIN) == LOW ||
        digitalRead(BTN_UP_PIN)   == LOW ||
        digitalRead(BTN_DOWN_PIN) == LOW ||
        digitalRead(BTN_EXIT_PIN) == LOW) {
        last_menu_activity_ms = now;
    }

    // 3. Auto-close settings popup after inactivity timeout (cancels unsaved odometer edit safely)
    if (now - last_menu_activity_ms >= SETTINGS_MENU_TIMEOUT_MS) {
        close(car);
        return true;
    }

    // 3. Dedicated handling for ODOMETER replacement-mileage page
    if (car.settings_mode == SettingsMode::ODOMETER) {
        if (!car.odo_edit_active) {
            uint32_t live_tenths = ((car.odometer_km % 1000000UL) * 10UL) + (car.odo_tenths % 10U);
            car.odo_edit_tenths = live_tenths;

            if (CityElButtons::pressed(BTN_CONF_PIN, 0, 0)) {
                if (car.speed_kmh == 0) {
                    car.odo_edit_active   = true;
                    car.odo_edit_digit    = 0;
                    car.odo_edit_tenths   = live_tenths;
                    last_menu_activity_ms = now;
                    return true;
                } else {
                    close(car);
                    return true;
                }
            }
            return false;
        }

        // Cancel immediately if vehicle starts moving while editing
        if (car.speed_kmh > 0) {
            car.odo_edit_active = false;
            return true;
        }

        if (CityElButtons::pressed(BTN_CONF_PIN, 0, 0)) {
            last_menu_activity_ms = now;
            if (car.odo_edit_digit < 6) {
                car.odo_edit_digit++;
            } else {
                CityElOdometer::setTotalTenthsKm(car, car.odo_edit_tenths);
                close(car);
            }
            return true;
        }

        bool up   = CityElButtons::pressed(BTN_UP_PIN, 450, 120);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 450, 120);
        if (up || down) {
            uint8_t d = (car.odo_edit_digit <= 6) ? car.odo_edit_digit : 6;
            uint32_t weight = ODO_DIGIT_WEIGHT[d];
            uint8_t cur_digit = static_cast<uint8_t>((car.odo_edit_tenths / weight) % 10UL);
            uint8_t next_digit = up ? static_cast<uint8_t>((cur_digit + 1U) % 10U)
                                    : static_cast<uint8_t>((cur_digit + 9U) % 10U);
            car.odo_edit_tenths = car.odo_edit_tenths - (cur_digit * weight) + (next_digit * weight);
            last_menu_activity_ms = now;
            return true;
        }
        return false;
    }

    // 4. CONF confirms and closes the settings popup (for SOUND / VOLUME / BRIGHTNESS)
    if (CityElButtons::pressed(BTN_CONF_PIN, 0, 0)) {
        close(car);
        return true;
    }

    // 4. Rocker UP / DOWN adjusts the active setting
    if (car.settings_mode == SettingsMode::BLINKER_SOUND) {
        bool up   = CityElButtons::pressed(BTN_UP_PIN, 0, 0);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 0, 0);
        if (up || down) {
            // DOWN moves downward (+1) through the 4 stacked sound rows; UP moves upward (-1)
            saved_blinker_sound = CityElAudio::stepBlinkerSound(down ? 1 : -1);
            car.blinker_sound   = saved_blinker_sound;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        }
    } else if (car.settings_mode == SettingsMode::EVENT_SOUNDS) {
        bool up   = CityElButtons::pressed(BTN_UP_PIN, 0, 0);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 0, 0);
        if (up) {
            saved_startup_sound_enabled = !saved_startup_sound_enabled;
            car.startup_sound_enabled   = saved_startup_sound_enabled;
            if (saved_startup_sound_enabled) {
                CityElAudio::playStartupSound();
            }
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (down) {
            saved_shutdown_sound_enabled = !saved_shutdown_sound_enabled;
            car.shutdown_sound_enabled   = saved_shutdown_sound_enabled;
            if (saved_shutdown_sound_enabled) {
                CityElAudio::playPowerDownSound(false);
            }
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        }
    } else if (car.settings_mode == SettingsMode::SOUND_VOLUME) {
        bool up   = CityElButtons::pressed(BTN_UP_PIN, 450, 120);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 450, 120);
        if (up && saved_sound_volume_level < SOUND_VOLUME_MAX_LEVEL) {
            saved_sound_volume_level++;
            car.sound_volume_level = saved_sound_volume_level;
            CityElAudio::setVolumeLevel(saved_sound_volume_level);
            CityElAudio::playBlinkerSound(true);
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (down && saved_sound_volume_level > 0) {
            saved_sound_volume_level--;
            car.sound_volume_level = saved_sound_volume_level;
            CityElAudio::setVolumeLevel(saved_sound_volume_level);
            if (saved_sound_volume_level > 0) {
                CityElAudio::playBlinkerSound(true);
            }
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (up || down) {
            last_menu_activity_ms = now;
        }
    } else if (car.settings_mode == SettingsMode::BRIGHTNESS) {
        bool up   = CityElButtons::pressed(BTN_UP_PIN, 450, 120);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 450, 120);
        if (up && saved_frontlight_level < FRONT_LIGHT_MAX_LEVEL) {
            saved_frontlight_level++;
            car.frontlight_level = saved_frontlight_level;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (down && saved_frontlight_level > 0) {
            saved_frontlight_level--;
            car.frontlight_level = saved_frontlight_level;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (up || down) {
            // Keep popup alive even if already clamped at 0% or 100%
            last_menu_activity_ms = now;
        }
    } else if (car.settings_mode == SettingsMode::SPEED_CALIB) {
        bool raw_held = (digitalRead(BTN_UP_PIN) == LOW) || (digitalRead(BTN_DOWN_PIN) == LOW);
        if (!raw_held) {
            speed_hold_since_ms = 0;
        } else if (speed_hold_since_ms == 0) {
            speed_hold_since_ms = now;
        }

        bool up   = CityElButtons::pressed(BTN_UP_PIN, 450, 110);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 450, 110);
        bool fast_step = (speed_hold_since_ms != 0) && ((now - speed_hold_since_ms) >= SPEED_FAST_HOLD_MS);
        uint16_t step = fast_step ? SPEED_MULTIPLIER_PERMILLE_FAST : SPEED_MULTIPLIER_PERMILLE_STEP;

        if (up && saved_speed_multiplier_permille < SPEED_MULTIPLIER_PERMILLE_MAX) {
            uint16_t next_val = saved_speed_multiplier_permille + step;
            if (fast_step) {
                next_val = static_cast<uint16_t>((next_val / step) * step);
            }
            if (next_val > SPEED_MULTIPLIER_PERMILLE_MAX) {
                next_val = SPEED_MULTIPLIER_PERMILLE_MAX;
            }
            saved_speed_multiplier_permille = next_val;
            car.speed_multiplier_permille   = saved_speed_multiplier_permille;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (down && saved_speed_multiplier_permille > SPEED_MULTIPLIER_PERMILLE_MIN) {
            uint16_t next_val = (saved_speed_multiplier_permille > SPEED_MULTIPLIER_PERMILLE_MIN + step)
                              ? static_cast<uint16_t>(saved_speed_multiplier_permille - step)
                              : SPEED_MULTIPLIER_PERMILLE_MIN;
            if (fast_step && next_val > SPEED_MULTIPLIER_PERMILLE_MIN) {
                next_val = static_cast<uint16_t>(((next_val + step - 1U) / step) * step);
            }
            if (next_val < SPEED_MULTIPLIER_PERMILLE_MIN) {
                next_val = SPEED_MULTIPLIER_PERMILLE_MIN;
            }
            saved_speed_multiplier_permille = next_val;
            car.speed_multiplier_permille   = saved_speed_multiplier_permille;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        } else if (up || down) {
            last_menu_activity_ms = now;
        }
    } else if (car.settings_mode == SettingsMode::EPD_MODE) {
        bool up   = CityElButtons::pressed(BTN_UP_PIN, 0, 0);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 0, 0);
        if (up || down) {
            saved_epd_partial_mode = (saved_epd_partial_mode == EpdPartialMode::OTP_KEEPALIVE)
                                   ? EpdPartialMode::CUSTOM_FAST_LUT
                                   : EpdPartialMode::OTP_KEEPALIVE;
            car.epd_partial_mode   = saved_epd_partial_mode;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
        }
    }

    return changed;
}

}
