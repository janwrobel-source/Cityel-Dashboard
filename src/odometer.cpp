#include "odometer.h"
#include "config.h"
#include "pins.h"

#include <Preferences.h>
#include <Wire.h>
#include <esp_rom_crc.h>
#include <stddef.h>
#include <string.h>

namespace {

constexpr uint32_t ODO_MAGIC_V2       = 0x4F444F32UL; // "ODO2"
constexpr uint32_t MM_PER_TENTH_KM    = 100000UL;     // 0.1 km = 100,000 mm
constexpr uint32_t MAX_DISPLAY_TENTHS = 9999999UL;    // 999,999.9 km

// Legacy 8-byte v1 layout (Slot A: 0x0000..0x0007, Slot B: 0x0008..0x000F).
// Retained for automatic, crash-safe first-boot migration to 16-byte v2 records.
struct LegacyOdoRecordV1 {
    uint32_t total_tenths_km;
    uint32_t crc;
};
static_assert(sizeof(LegacyOdoRecordV1) == 8, "LegacyOdoRecordV1 must be 8 bytes");

// Current 16-byte v2 layout (Slot A: 0x0000..0x000F, Slot B: 0x0010..0x001F).
// Stores both 0.1 km tenths and exact sub-tenth millimeters (0..99,999 mm).
struct OdoRecord {
    uint32_t magic;
    uint32_t total_tenths_km;
    uint32_t sub_tenth_mm;
    uint32_t crc;
};
static_assert(sizeof(OdoRecord) == 16, "OdoRecord must be 16 bytes");

bool fram_online = false;
Preferences odo_prefs;

uint32_t current_tenths     = 0;
uint32_t sub_tenth_mm       = 0;
uint32_t last_saved_tenths  = 0;
uint32_t last_saved_sub_mm  = 0;
uint32_t zero_speed_since_ms = 0;

uint32_t calcLegacyCrc(uint32_t val) {
    uint32_t crc = esp_rom_crc32_le(
        0xA5A55A5AUL, reinterpret_cast<const uint8_t*>(&val), sizeof(val)
    );
    return (crc == 0) ? 1UL : crc;
}

uint32_t calcRecordCrc(const OdoRecord &rec) {
    uint32_t crc = esp_rom_crc32_le(
        0xA5A55A5AUL,
        reinterpret_cast<const uint8_t*>(&rec),
        offsetof(OdoRecord, crc)
    );
    return (crc == 0) ? 1UL : crc;
}

bool isValidLegacy(const LegacyOdoRecordV1 &rec) {
    return rec.crc != 0 && rec.crc == calcLegacyCrc(rec.total_tenths_km);
}

bool isValidRecord(const OdoRecord &rec) {
    return rec.magic == ODO_MAGIC_V2 &&
           rec.sub_tenth_mm < MM_PER_TENTH_KM &&
           rec.crc != 0 &&
           rec.crc == calcRecordCrc(rec);
}

uint64_t totalDistanceMm(const OdoRecord &rec) {
    return static_cast<uint64_t>(rec.total_tenths_km) * static_cast<uint64_t>(MM_PER_TENTH_KM) +
           static_cast<uint64_t>(rec.sub_tenth_mm);
}

OdoRecord buildRecord(uint32_t tenths_val, uint32_t sub_mm_val) {
    OdoRecord rec{};
    rec.magic           = ODO_MAGIC_V2;
    rec.total_tenths_km = tenths_val;
    rec.sub_tenth_mm    = sub_mm_val % MM_PER_TENTH_KM;
    rec.crc             = calcRecordCrc(rec);
    return rec;
}

bool readFramBytes(uint16_t addr, void *dst, size_t len) {
    Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
    Wire.write(static_cast<uint8_t>(addr >> 8));
    Wire.write(static_cast<uint8_t>(addr & 0xFF));
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    if (Wire.requestFrom(ODO_FRAM_I2C_ADDR, static_cast<uint8_t>(len)) != len) {
        return false;
    }
    uint8_t *out = static_cast<uint8_t*>(dst);
    for (size_t i = 0; i < len; i++) {
        out[i] = Wire.read();
    }
    return true;
}

bool writeFramSlot(uint16_t addr, const OdoRecord &rec) {
    for (uint8_t attempt = 0; attempt < 2; attempt++) {
        Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
        Wire.write(static_cast<uint8_t>(addr >> 8));
        Wire.write(static_cast<uint8_t>(addr & 0xFF));
        Wire.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(OdoRecord));
        if (Wire.endTransmission() == 0) {
            return true;
        }
    }
    return false;
}

void saveOdometer(uint32_t tenths_val, uint32_t sub_mm_val) {
    uint32_t clean_sub_mm = sub_mm_val % MM_PER_TENTH_KM;
    OdoRecord rec = buildRecord(tenths_val, clean_sub_mm);
    bool saved_ok = false;

    if (fram_online) {
        // Write Slot B (0x0010) before Slot A (0x0000) so first-boot v1->v2 migration
        // never overwrites legacy bytes at 0x0000..0x000F until Slot B is safely committed.
        bool okB = writeFramSlot(FRAM_ODO_SLOT_B_ADDR, rec);
        bool okA = writeFramSlot(FRAM_ODO_SLOT_A_ADDR, rec);
        saved_ok = okA || okB;
        if (!saved_ok) {
            Serial.println("[ODO] WARNING: FRAM write failed on both slots!");
        }
    } else {
        size_t wB = odo_prefs.putBytes("slotB", &rec, sizeof(OdoRecord));
        size_t wA = odo_prefs.putBytes("slotA", &rec, sizeof(OdoRecord));
        saved_ok = (wA == sizeof(OdoRecord)) || (wB == sizeof(OdoRecord));
    }

    if (saved_ok) {
        last_saved_tenths = tenths_val;
        last_saved_sub_mm = clean_sub_mm;
        Serial.printf("[ODO] Saved to NVM: %lu.%lu km (+%lu.%02lu m)\n",
                      static_cast<unsigned long>(tenths_val / 10UL),
                      static_cast<unsigned long>(tenths_val % 10UL),
                      static_cast<unsigned long>(clean_sub_mm / 1000UL),
                      static_cast<unsigned long>((clean_sub_mm % 1000UL) / 10UL));
    }
}

} // namespace

namespace CityElOdometer {

void syncToState(CityElState &car) {
    car.odometer_km = current_tenths / 10UL;
    car.odo_tenths  = current_tenths % 10UL;
}

void begin(CityElState &car) {
    // Auto-detect I2C FRAM (Wire.begin was already called in setup())
    Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
    fram_online = (Wire.endTransmission() == 0);

    OdoRecord slotA{}, slotB{};
    LegacyOdoRecordV1 legA{}, legB{};
    bool have_legacy_candidates = false;

    if (fram_online) {
        Serial.printf("[ODO] I2C FRAM detected at 0x%02X! Using 0.1km + power-loss mm FRAM storage.\n",
                      ODO_FRAM_I2C_ADDR);
        readFramBytes(FRAM_ODO_SLOT_A_ADDR, &slotA, sizeof(OdoRecord));
        readFramBytes(FRAM_ODO_SLOT_B_ADDR, &slotB, sizeof(OdoRecord));
        // Bytes 0x0000..0x000F also hold legacy 8-byte Slot A + Slot B prior to v2 upgrade
        memcpy(&legA, reinterpret_cast<const uint8_t*>(&slotA),     sizeof(LegacyOdoRecordV1));
        memcpy(&legB, reinterpret_cast<const uint8_t*>(&slotA) + 8, sizeof(LegacyOdoRecordV1));
        have_legacy_candidates = true;
    } else {
        Serial.printf("[ODO] FRAM not found at 0x%02X -> Using ESP32 NVS Flash (save-on-stop).\n",
                      ODO_FRAM_I2C_ADDR);
        odo_prefs.begin("cityel_odo", false);
        size_t lenA = odo_prefs.getBytesLength("slotA");
        size_t lenB = odo_prefs.getBytesLength("slotB");
        if (lenA == sizeof(OdoRecord)) {
            odo_prefs.getBytes("slotA", &slotA, sizeof(OdoRecord));
        } else if (lenA == sizeof(LegacyOdoRecordV1)) {
            odo_prefs.getBytes("slotA", &legA, sizeof(LegacyOdoRecordV1));
            have_legacy_candidates = true;
        }
        if (lenB == sizeof(OdoRecord)) {
            odo_prefs.getBytes("slotB", &slotB, sizeof(OdoRecord));
        } else if (lenB == sizeof(LegacyOdoRecordV1)) {
            odo_prefs.getBytes("slotB", &legB, sizeof(LegacyOdoRecordV1));
            have_legacy_candidates = true;
        }
    }

    bool validA = isValidRecord(slotA);
    bool validB = isValidRecord(slotB);

    if (validA && validB) {
        const OdoRecord &winner = (totalDistanceMm(slotA) >= totalDistanceMm(slotB)) ? slotA : slotB;
        current_tenths = winner.total_tenths_km;
        sub_tenth_mm   = winner.sub_tenth_mm;
        last_saved_tenths = current_tenths;
        last_saved_sub_mm = sub_tenth_mm;
        if (memcmp(&slotA, &slotB, sizeof(OdoRecord)) != 0) {
            saveOdometer(current_tenths, sub_tenth_mm); // Repair stale slot
        }
    } else if (validA) {
        current_tenths = slotA.total_tenths_km;
        sub_tenth_mm   = slotA.sub_tenth_mm;
        saveOdometer(current_tenths, sub_tenth_mm); // Repair Slot B
    } else if (validB) {
        current_tenths = slotB.total_tenths_km;
        sub_tenth_mm   = slotB.sub_tenth_mm;
        saveOdometer(current_tenths, sub_tenth_mm); // Repair Slot A
    } else {
        bool legValidA = have_legacy_candidates && isValidLegacy(legA);
        bool legValidB = have_legacy_candidates && isValidLegacy(legB);
        if (legValidA || legValidB) {
            current_tenths = (legValidA && legValidB)
                           ? max(legA.total_tenths_km, legB.total_tenths_km)
                           : (legValidA ? legA.total_tenths_km : legB.total_tenths_km);
            sub_tenth_mm   = 0;
            Serial.printf("[ODO] Migrating v1 odometer (%lu.%lu km) -> v2 millimeter record\n",
                          static_cast<unsigned long>(current_tenths / 10UL),
                          static_cast<unsigned long>(current_tenths % 10UL));
            saveOdometer(current_tenths, sub_tenth_mm);
        } else {
            current_tenths = (car.odometer_km * 10UL) + (car.odo_tenths % 10U);
            sub_tenth_mm   = 0;
            saveOdometer(current_tenths, sub_tenth_mm);
        }
    }

    syncToState(car);
    Serial.printf("[ODO] Initialized: %lu.%u km (+%lu.%02lu m)\n",
                  static_cast<unsigned long>(car.odometer_km),
                  static_cast<unsigned>(car.odo_tenths),
                  static_cast<unsigned long>(sub_tenth_mm / 1000UL),
                  static_cast<unsigned long>((sub_tenth_mm % 1000UL) / 10UL));
}

bool addDistanceMm(CityElState &car, uint32_t delta_mm) {
    bool odo_changed = false;
    sub_tenth_mm += delta_mm;

    while (sub_tenth_mm >= MM_PER_TENTH_KM) { // 100,000 mm = 0.1 km
        sub_tenth_mm -= MM_PER_TENTH_KM;
        current_tenths++;
        odo_changed = true;
    }

    if (odo_changed) {
        syncToState(car);
        // Save during driving only on 0.1 km rollovers; exact sub-tenth millimeters
        // are flushed once on 12V power-loss via flush() to keep the I2C bus quiet.
        if (fram_online) {
            saveOdometer(current_tenths, sub_tenth_mm);
        }
    }

    return odo_changed;
}

void setTotalTenthsKm(CityElState &car, uint32_t total_tenths_km) {
    uint32_t clamped = (total_tenths_km > MAX_DISPLAY_TENTHS) ? MAX_DISPLAY_TENTHS : total_tenths_km;
    current_tenths = clamped;
    sub_tenth_mm   = 0;
    saveOdometer(current_tenths, sub_tenth_mm);
    syncToState(car);
    Serial.printf("[ODO] Manually set mileage for dashboard replacement: %lu.%u km\n",
                  static_cast<unsigned long>(car.odometer_km),
                  static_cast<unsigned>(car.odo_tenths));
}

void updateSaveOnStop(const CityElState &car) {
    if (car.speed_kmh == 0) {
        if (zero_speed_since_ms == 0) {
            zero_speed_since_ms = millis();
        }
    } else {
        zero_speed_since_ms = 0;
    }

    // Save-on-Stop (NVS fallback mode only): persist 0.1 km ticks once stopped for >= 2s
    if (!fram_online && current_tenths != last_saved_tenths &&
        car.speed_kmh == 0 && zero_speed_since_ms != 0 &&
        (millis() - zero_speed_since_ms >= 2000UL)) {
        saveOdometer(current_tenths, sub_tenth_mm);
    }
}

void flush() {
    if (current_tenths != last_saved_tenths || sub_tenth_mm != last_saved_sub_mm) {
        saveOdometer(current_tenths, sub_tenth_mm);
    }
}

} // namespace CityElOdometer
