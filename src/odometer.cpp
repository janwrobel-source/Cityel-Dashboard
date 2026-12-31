#include "odometer.h"
#include "pins.h"

#include <Preferences.h>
#include <Wire.h>
#include <esp_rom_crc.h>

namespace {

bool fram_online = false;

struct OdoRecord {
    uint32_t total_tenths_km;
    uint32_t crc;
};

Preferences odo_prefs;
uint32_t current_tenths = 0;
uint32_t last_saved_tenths = 0;
uint32_t sub_tenth_mm = 0;
uint32_t zero_speed_since_ms = 0;

uint32_t calcCrc(uint32_t val) {
    uint32_t crc = esp_rom_crc32_le(0xA5A55A5AUL, reinterpret_cast<const uint8_t*>(&val), sizeof(val));
    return (crc == 0) ? 1UL : crc;
}

bool writeFramSlot(uint8_t slot, const OdoRecord &rec) {
    uint16_t addr = slot * sizeof(OdoRecord);
    for (uint8_t attempt = 0; attempt < 2; attempt++) {
        Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
        Wire.write((uint8_t)(addr >> 8));
        Wire.write((uint8_t)(addr & 0xFF));
        Wire.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(OdoRecord));
        if (Wire.endTransmission() == 0) return true;
    }
    return false;
}

void saveOdometer(uint32_t tenths_val) {
    OdoRecord rec = { tenths_val, calcCrc(tenths_val) };
    bool saved_ok = false;

    if (fram_online) {
        bool okA = writeFramSlot(0, rec);
        bool okB = writeFramSlot(1, rec);
        saved_ok = okA || okB;
        if (!saved_ok) {
            Serial.println("[ODO] WARNING: FRAM write failed on both slots!");
        }
    } else {
        size_t wA = odo_prefs.putBytes("slotA", &rec, sizeof(OdoRecord));
        size_t wB = odo_prefs.putBytes("slotB", &rec, sizeof(OdoRecord));
        saved_ok = (wA == sizeof(OdoRecord)) || (wB == sizeof(OdoRecord));
    }

    if (saved_ok) {
        last_saved_tenths = tenths_val;
        Serial.printf("[ODO] Saved to NVM: %lu.%lu km\n",
                      (unsigned long)(tenths_val / 10UL), (unsigned long)(tenths_val % 10UL));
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

    OdoRecord slotA = {0, 0}, slotB = {0, 0};

    if (fram_online) {
        Serial.printf("[ODO] I2C FRAM detected at 0x%02X! Using real-time 0.1km FRAM storage.\n", ODO_FRAM_I2C_ADDR);
        for (uint8_t slot = 0; slot < 2; slot++) {
            uint16_t addr = slot * sizeof(OdoRecord);
            Wire.beginTransmission(ODO_FRAM_I2C_ADDR);
            Wire.write((uint8_t)(addr >> 8));
            Wire.write((uint8_t)(addr & 0xFF));
            if (Wire.endTransmission(false) == 0 &&
                Wire.requestFrom((uint8_t)ODO_FRAM_I2C_ADDR, (uint8_t)sizeof(OdoRecord)) == sizeof(OdoRecord)) {
                uint8_t *dst = reinterpret_cast<uint8_t*>(slot == 0 ? &slotA : &slotB);
                for (size_t i = 0; i < sizeof(OdoRecord); i++) dst[i] = Wire.read();
            }
        }
    } else {
        Serial.printf("[ODO] FRAM not found at 0x%02X -> Using ESP32 NVS Flash (save-on-stop).\n", ODO_FRAM_I2C_ADDR);
        odo_prefs.begin("cityel_odo", false);
        odo_prefs.getBytes("slotA", &slotA, sizeof(OdoRecord));
        odo_prefs.getBytes("slotB", &slotB, sizeof(OdoRecord));
    }

    // Validate both slots and choose the highest valid mileage to prevent rollback
    bool validA = (slotA.crc != 0 && slotA.crc == calcCrc(slotA.total_tenths_km));
    bool validB = (slotB.crc != 0 && slotB.crc == calcCrc(slotB.total_tenths_km));

    if (validA && validB) {
        current_tenths = max(slotA.total_tenths_km, slotB.total_tenths_km);
        if (slotA.total_tenths_km != slotB.total_tenths_km) {
            saveOdometer(current_tenths); // Repair stale slot
        }
    } else if (validA) {
        current_tenths = slotA.total_tenths_km;
        saveOdometer(current_tenths); // Repair corrupted slot B
    } else if (validB) {
        current_tenths = slotB.total_tenths_km;
        saveOdometer(current_tenths); // Repair corrupted slot A
    } else {
        current_tenths = (car.odometer_km * 10UL) + (car.odo_tenths % 10);
        saveOdometer(current_tenths);
    }

    last_saved_tenths = current_tenths;
    syncToState(car);
    Serial.printf("[ODO] Initialized: %lu.%u km\n", (unsigned long)car.odometer_km, car.odo_tenths);
}

bool addDistanceMm(CityElState &car, uint32_t delta_mm) {
    bool odo_changed = false;
    sub_tenth_mm += delta_mm;

    while (sub_tenth_mm >= 100000UL) { // 100,000 mm = 0.1 km
        sub_tenth_mm -= 100000UL;
        current_tenths++;
        syncToState(car);
        odo_changed = true;
        if (fram_online) saveOdometer(current_tenths);
    }

    return odo_changed;
}

void setTotalTenthsKm(CityElState &car, uint32_t total_tenths_km) {
    constexpr uint32_t MAX_DISPLAY_TENTHS = 9999999UL; // 999,999.9 km
    uint32_t clamped = (total_tenths_km > MAX_DISPLAY_TENTHS) ? MAX_DISPLAY_TENTHS : total_tenths_km;
    current_tenths = clamped;
    sub_tenth_mm = 0;
    saveOdometer(current_tenths);
    syncToState(car);
    Serial.printf("[ODO] Manually set mileage for dashboard replacement: %lu.%u km\n",
                  static_cast<unsigned long>(car.odometer_km), static_cast<unsigned>(car.odo_tenths));
}

void updateSaveOnStop(const CityElState &car) {
    if (car.speed_kmh == 0) {
        if (zero_speed_since_ms == 0) zero_speed_since_ms = millis();
    } else {
        zero_speed_since_ms = 0;
    }

    // Save-on-Stop (NVS fallback mode): persist mileage once stopped for >= 2s
    if (!fram_online && current_tenths != last_saved_tenths &&
        car.speed_kmh == 0 && zero_speed_since_ms != 0 &&
        (millis() - zero_speed_since_ms >= 2000UL)) {
        saveOdometer(current_tenths);
    }
}

void flush() {
    if (current_tenths != last_saved_tenths) {
        saveOdometer(current_tenths);
    }
}

}
