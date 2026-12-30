#include "user_settings.h"
#include "button_input.h"
#include "config.h"
#include "pins.h"
#include "sound_clicks.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_rom_crc.h>
#include <stddef.h>
#include <string.h>

namespace {

constexpr uint16_t SETTINGS_MAGIC   = 0xCE51U; // "CityEl Settings v1"
constexpr uint8_t  SETTINGS_VERSION = 1U;

struct SettingsRecord {
    uint16_t magic;
    uint8_t  version;
    uint8_t  blinker_sound;
    uint8_t  frontlight_level;
    uint8_t  reserved[3];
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

BlinkerSound saved_blinker_sound = DEFAULT_BLINKER_SOUND;
uint8_t saved_frontlight_level   = DEFAULT_FRONT_LIGHT_LEVEL;
uint32_t current_sequence        = 0;
uint32_t last_menu_activity_ms   = 0;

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
           (rec.version == SETTINGS_VERSION) &&
           (rec.crc != 0) &&
           (rec.crc == calcRecordCrc(rec));
}

BlinkerSound sanitizeBlinkerSound(uint8_t raw) {
    return (raw == static_cast<uint8_t>(BlinkerSound::C64_BLIP))
         ? BlinkerSound::C64_BLIP
         : BlinkerSound::RELAY_CLICK;
}

uint8_t sanitizeBrightnessLevel(uint8_t raw) {
    return (raw <= FRONT_LIGHT_MAX_LEVEL) ? raw : DEFAULT_FRONT_LIGHT_LEVEL;
}

SettingsRecord buildRecord(BlinkerSound sound, uint8_t level, uint32_t seq) {
    SettingsRecord rec = {};
    rec.magic            = SETTINGS_MAGIC;
    rec.version          = SETTINGS_VERSION;
    rec.blinker_sound    = static_cast<uint8_t>(sound);
    rec.frontlight_level = sanitizeBrightnessLevel(level);
    rec.sequence         = seq;
    rec.crc              = calcRecordCrc(rec);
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
        Serial.printf("[CFG] Saved settings (%s): sound=%s, brightness=%u%% (seq=%lu)\n",
                      fram_online ? "FRAM" : "NVS",
                      rec.blinker_sound == static_cast<uint8_t>(BlinkerSound::C64_BLIP)
                          ? "C64_BLIP" : "RELAY_CLICK",
                      static_cast<unsigned>(rec.frontlight_level * 10U),
                      static_cast<unsigned long>(rec.sequence));
    }
}

void persistCurrentSettings(bool immediate_even_if_nvs) {
    current_sequence++;
    if (fram_online || immediate_even_if_nvs) {
        SettingsRecord rec = buildRecord(saved_blinker_sound, saved_frontlight_level, current_sequence);
        writeRecordToStorage(rec);
    } else {
        // Defer flash writes until settings popup closes (or power-loss flush) to avoid NVS wear on key repeat
        nvs_dirty = true;
    }
}

} // namespace

namespace CityElSettings {

void syncToState(CityElState &car) {
    car.blinker_sound    = saved_blinker_sound;
    car.frontlight_level = saved_frontlight_level;
    CityElAudio::setBlinkerSound(saved_blinker_sound);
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
        saved_blinker_sound    = sanitizeBlinkerSound(winner.blinker_sound);
        saved_frontlight_level = sanitizeBrightnessLevel(winner.frontlight_level);
        current_sequence       = winner.sequence;

        if (memcmp(&slotA, &slotB, sizeof(SettingsRecord)) != 0) {
            SettingsRecord repaired = buildRecord(saved_blinker_sound, saved_frontlight_level, current_sequence);
            writeRecordToStorage(repaired);
        }
    } else if (validA) {
        saved_blinker_sound    = sanitizeBlinkerSound(slotA.blinker_sound);
        saved_frontlight_level = sanitizeBrightnessLevel(slotA.frontlight_level);
        current_sequence       = slotA.sequence;
        writeRecordToStorage(buildRecord(saved_blinker_sound, saved_frontlight_level, current_sequence));
    } else if (validB) {
        saved_blinker_sound    = sanitizeBlinkerSound(slotB.blinker_sound);
        saved_frontlight_level = sanitizeBrightnessLevel(slotB.frontlight_level);
        current_sequence       = slotB.sequence;
        writeRecordToStorage(buildRecord(saved_blinker_sound, saved_frontlight_level, current_sequence));
    } else {
        saved_blinker_sound    = DEFAULT_BLINKER_SOUND;
        saved_frontlight_level = DEFAULT_FRONT_LIGHT_LEVEL;
        current_sequence       = 1;
        writeRecordToStorage(buildRecord(saved_blinker_sound, saved_frontlight_level, current_sequence));
    }

    car.settings_mode = SettingsMode::NONE;
    syncToState(car);
    Serial.printf("[CFG] Initialized (%s): sound=%s, brightness=%u%%\n",
                  fram_online ? "FRAM" : "NVS",
                  saved_blinker_sound == BlinkerSound::C64_BLIP ? "C64_BLIP" : "RELAY_CLICK",
                  static_cast<unsigned>(saved_frontlight_level * 10U));
}

void close(CityElState &car) {
    car.settings_mode = SettingsMode::NONE;
    flush();
}

void flush() {
    if (!fram_online && nvs_dirty) {
        SettingsRecord rec = buildRecord(saved_blinker_sound, saved_frontlight_level, current_sequence);
        writeRecordToStorage(rec);
    }
}

bool update(CityElState &car) {
    if (!ENABLE_BLINKER_SOUND_BUTTON) return false;

    uint32_t now = millis();
    bool changed = false;

    // 1. MENU button cycles: NONE -> BLINKER_SOUND -> BRIGHTNESS -> NONE
    if (CityElButtons::pressed(BTN_MENU_PIN, 0, 0)) {
        if (car.clock_set_mode != ClockSetMode::NONE) {
            car.clock_set_mode = ClockSetMode::NONE;
        }

        if (car.settings_mode == SettingsMode::NONE) {
            car.settings_mode = SettingsMode::BLINKER_SOUND;
            last_menu_activity_ms = now;
        } else if (car.settings_mode == SettingsMode::BLINKER_SOUND) {
            car.settings_mode = SettingsMode::BRIGHTNESS;
            last_menu_activity_ms = now;
        } else {
            close(car);
        }
        return true;
    }

    if (car.settings_mode == SettingsMode::NONE) {
        return false;
    }

    // 2. Auto-close settings popup after inactivity timeout
    if (now - last_menu_activity_ms >= SETTINGS_MENU_TIMEOUT_MS) {
        close(car);
        return true;
    }

    // 3. CONF confirms and closes the settings popup
    if (CityElButtons::pressed(BTN_CONF_PIN, 0, 0)) {
        close(car);
        return true;
    }

    // 4. Rocker UP / DOWN adjusts the active setting
    if (car.settings_mode == SettingsMode::BLINKER_SOUND) {
        bool up   = CityElButtons::pressed(BTN_UP_PIN, 0, 0);
        bool down = CityElButtons::pressed(BTN_DOWN_PIN, 0, 0);
        if (up || down) {
            saved_blinker_sound = CityElAudio::toggleBlinkerSound();
            car.blinker_sound   = saved_blinker_sound;
            persistCurrentSettings(false);
            last_menu_activity_ms = now;
            changed = true;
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
    }

    return changed;
}

}
