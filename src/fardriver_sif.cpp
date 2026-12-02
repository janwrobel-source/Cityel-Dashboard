#include "fardriver_sif.h"
#include "config.h"
#include "pins.h"

#include <Preferences.h>
#include <Wire.h>
#include <esp_rom_crc.h>
#include <soc/gpio_struct.h>

static_assert(HALL_WHEEL_CIRCUMFERENCE_MM > 0, "HALL_WHEEL_CIRCUMFERENCE_MM must be > 0");
static_assert(HALL_PULSES_PER_REV > 0, "HALL_PULSES_PER_REV must be > 0");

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
uint64_t last_pkt_us = 0;
uint32_t last_handled_seq = 0;
uint32_t zero_speed_since_ms = 0;

portMUX_TYPE sif_mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t sif_rx_buf[12];
uint64_t sif_pkt_us = 0;
uint32_t sif_pkt_seq = 0;

uint32_t hall_pulse_count = 0;
uint64_t hall_last_pulse_us = 0;
uint32_t hall_last_period_us = 0;
uint32_t hall_handled_pulses = 0;
uint32_t hall_pulse_accum = 0;

uint32_t calcCrc(uint32_t val) {
    uint32_t crc = esp_rom_crc32_le(0xA5A55A5AUL, reinterpret_cast<const uint8_t*>(&val), sizeof(val));
    return (crc == 0) ? 1UL : crc;
}

inline bool IRAM_ATTR readSifPinFast() {
    if constexpr (FARD_SIF_PIN < 32) {
        return ((GPIO.in >> FARD_SIF_PIN) & 0x1U) != 0;
    } else {
        return ((GPIO.in1.val >> (FARD_SIF_PIN - 32)) & 0x1U) != 0;
    }
}

void IRAM_ATTR onEdgeISR() {
    static uint64_t last_edge_us = 0;
    static uint32_t low_duration_us = 0;
    static uint8_t rx_work[12];
    static int8_t bit_index = -1;

    uint64_t now = esp_timer_get_time();
    uint32_t dur = (uint32_t)(now - last_edge_us);
    last_edge_us = now;

    bool wire_high = readSifPinFast();
    if (SIF_INVERTED_BY_OPTO) wire_high = !wire_high;

    if (wire_high) {
        low_duration_us = dur;
    } else {
        uint32_t high_duration_us = dur;

        if (low_duration_us > 10000 && low_duration_us > (high_duration_us * 12)) {
            bit_index = 0;
            for (int i = 0; i < 12; i++) rx_work[i] = 0;
            return;
        }

        if (bit_index >= 0 && bit_index < 96) {
            if (low_duration_us < 120 || high_duration_us < 120 ||
                low_duration_us > 6000 || high_duration_us > 6000) {
                bit_index = -1;
                return;
            }

            if (low_duration_us > high_duration_us) {
                rx_work[bit_index >> 3] |= (0x80 >> (bit_index & 7));
            }

            if (++bit_index == 96) {
                uint8_t xor_sum = 0;
                for (int i = 0; i < 11; i++) xor_sum ^= rx_work[i];
                if (xor_sum == rx_work[11]) {
                    portENTER_CRITICAL_ISR(&sif_mux);
                    for (int i = 0; i < 12; i++) sif_rx_buf[i] = rx_work[i];
                    sif_pkt_us = now;
                    sif_pkt_seq++;
                    portEXIT_CRITICAL_ISR(&sif_mux);
                }
                bit_index = -1;
            }
        }
    }
}

void IRAM_ATTR onHallEdgeISR() {
    uint64_t now = esp_timer_get_time();

    portENTER_CRITICAL_ISR(&sif_mux);
    if (hall_last_pulse_us > 0) {
        uint64_t dt = now - hall_last_pulse_us;
        if (dt < HALL_DEBOUNCE_US) {
            portEXIT_CRITICAL_ISR(&sif_mux);
            return;
        }
        hall_last_period_us = (dt > UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(dt);
    }
    hall_last_pulse_us = now;
    hall_pulse_count++;
    portEXIT_CRITICAL_ISR(&sif_mux);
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

bool addDistanceMm(CityElState &car, uint32_t delta_mm) {
    bool odo_changed = false;
    sub_tenth_mm += delta_mm;

    while (sub_tenth_mm >= 100000UL) { // 100,000 mm = 0.1 km
        sub_tenth_mm -= 100000UL;
        current_tenths++;
        CityElFarDriver::syncToState(car);
        odo_changed = true;
        if (fram_online) saveOdometer(current_tenths);
    }

    return odo_changed;
}

bool updateHall(CityElState &car, uint64_t now_us) {
    bool changed = false;

    uint32_t pulses = 0;
    uint64_t last_pulse_us = 0;
    uint32_t period_us = 0;

    portENTER_CRITICAL(&sif_mux);
    pulses = hall_pulse_count;
    last_pulse_us = hall_last_pulse_us;
    period_us = hall_last_period_us;
    portEXIT_CRITICAL(&sif_mux);

    // 1. Exact wheel-rotation distance counting (zero floating-point or rounding drift)
    uint32_t delta_pulses = pulses - hall_handled_pulses;
    hall_handled_pulses = pulses;

    if (delta_pulses > 0) {
        hall_pulse_accum += delta_pulses;
        uint32_t whole_revs = hall_pulse_accum / HALL_PULSES_PER_REV;
        hall_pulse_accum   %= HALL_PULSES_PER_REV;

        if (whole_revs > 0 && addDistanceMm(car, whole_revs * HALL_WHEEL_CIRCUMFERENCE_MM)) {
            changed = true;
        }
    }

    // 2. Speed from pulse period with smooth deceleration decay while waiting for next pulse
    uint8_t new_spd = 0;
    if (last_pulse_us > 0 && now_us >= last_pulse_us) {
        uint64_t elapsed_us = now_us - last_pulse_us;
        if (elapsed_us <= HALL_STALE_TIMEOUT_US &&
            period_us > 0 && period_us <= HALL_STALE_TIMEOUT_US) {
            uint64_t effective_period_us = (elapsed_us > period_us) ? elapsed_us : (uint64_t)period_us;
            float speed_f = ((float)HALL_WHEEL_CIRCUMFERENCE_MM * 3600.0f) /
                            ((float)HALL_PULSES_PER_REV * (float)effective_period_us);
            new_spd = (uint8_t)constrain(roundf(speed_f), 0, 99);
        }
    }

    if (new_spd != car.speed_kmh) {
        car.speed_kmh = new_spd;
        changed = true;
    }

    if (car.speed_kmh == 0) {
        if (zero_speed_since_ms == 0) zero_speed_since_ms = millis();
    } else {
        zero_speed_since_ms = 0;
    }

    // 3. Serial Debug Print
    if (SIF_DEBUG_SERIAL && (delta_pulses > 0 || car.speed_kmh > 0)) {
        static uint32_t last_dbg_ms = 0;
        if (millis() - last_dbg_ms > 1000) {
            last_dbg_ms = millis();
            Serial.printf("[HALL] Pulses:%lu Period:%lu us | Spd:%u km/h | Odo:%lu.%u km\n",
                          (unsigned long)pulses, (unsigned long)period_us,
                          car.speed_kmh, (unsigned long)car.odometer_km, car.odo_tenths);
        }
    }

    return changed;
}

}

namespace CityElFarDriver {

void syncToState(CityElState &car) {
    car.odometer_km = current_tenths / 10UL;
    car.odo_tenths  = current_tenths % 10UL;
}

void begin(CityElState &car) {
    // 1. Auto-detect I2C FRAM (Wire.begin was already called in setup())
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

    // 2. Attach Speedometer Interrupt on FARD_SIF_PIN (FarDriver SIF or Wheel Hall Sensor)
    pinMode(FARD_SIF_PIN, INPUT_PULLUP);
    if constexpr (SPEED_SOURCE == SpeedSource::HALL_SENSOR) {
        int edge = (HALL_TRIGGER_EDGE == HallTriggerEdge::FALLING_EDGE) ? FALLING : RISING;
        attachInterrupt(digitalPinToInterrupt(FARD_SIF_PIN), onHallEdgeISR, edge);
        Serial.printf("[HALL] Wheel Hall speedometer ready on GPIO %u (%lu mm/rev, %u pulses/rev) | Odo: %lu.%u km\n",
                      FARD_SIF_PIN, (unsigned long)HALL_WHEEL_CIRCUMFERENCE_MM,
                      (unsigned)HALL_PULSES_PER_REV, (unsigned long)car.odometer_km, car.odo_tenths);
    } else {
        attachInterrupt(digitalPinToInterrupt(FARD_SIF_PIN), onEdgeISR, CHANGE);
        Serial.printf("[SIF] FarDriver One-LIN ready on GPIO %u | Odo: %lu.%u km\n",
                      FARD_SIF_PIN, (unsigned long)car.odometer_km, car.odo_tenths);
    }
}

bool update(CityElState &car) {
    bool changed = false;
    uint64_t now_us = esp_timer_get_time();

    if constexpr (SPEED_SOURCE == SpeedSource::HALL_SENSOR) {
        changed = updateHall(car, now_us);
    } else {
        uint8_t pkt[12];
        uint64_t pkt_us = 0;
        uint32_t seq = 0;
        bool has_new_pkt = false;

        portENTER_CRITICAL(&sif_mux);
        if (sif_pkt_seq != last_handled_seq) {
            for (int i = 0; i < 12; i++) pkt[i] = sif_rx_buf[i];
            pkt_us = sif_pkt_us;
            seq = sif_pkt_seq;
            has_new_pkt = true;
        }
        portEXIT_CRITICAL(&sif_mux);

        if (has_new_pkt) {
            last_handled_seq = seq;

            // 1. Decode Speed (Bytes 7 & 8 Big-Endian)
            uint16_t raw_spd = ((uint16_t)pkt[7] << 8) | pkt[8];
            float speed_f    = (float)raw_spd / FARD_SPEED_DIVISOR;
            uint8_t new_spd  = (uint8_t)constrain(roundf(speed_f), 0, 99);

            // 2. Trapezoidal Odometer Integration using exact ISR packet timestamps
            if (last_pkt_us > 0 && pkt_us > last_pkt_us) {
                uint64_t dt_us = pkt_us - last_pkt_us;
                if (dt_us < 500000ULL) {
                    float avg_kmh = 0.5f * ((float)car.speed_kmh + speed_f);
                    uint32_t delta_mm = (uint32_t)((avg_kmh * (float)dt_us) / 3600.0f);
                    if (addDistanceMm(car, delta_mm)) {
                        changed = true;
                    }
                }
            }
            last_pkt_us = pkt_us;

            if (new_spd != car.speed_kmh) {
                car.speed_kmh = new_spd;
                changed       = true;
            }

            if (car.speed_kmh == 0) {
                if (zero_speed_since_ms == 0) zero_speed_since_ms = millis();
            } else {
                zero_speed_since_ms = 0;
            }

            // 3. Decode Dedicated Charger Connected Pin from FarDriver SIF Packet
            bool fard_chg = (pkt[FARD_CHARGER_BYTE] & FARD_CHARGER_MASK) != 0;
            if (fard_chg != car.charger_conn) {
                car.charger_conn = fard_chg;
                changed          = true;
            }

            // 4. Decode Gear from Byte 2 (Force 'N' if Charger Immobilizer / Park is active)
            char new_gear = 'N';
            if (!car.charger_conn) {
                if (pkt[2] & 0x04)      new_gear = 'R';
                else if (pkt[2] & 0x03) new_gear = 'F';
            }
            if (new_gear != car.gear) {
                car.gear = new_gear;
                changed  = true;
            }

            // 5. Decode Controller Fault / Overheat from Byte 1 (Bit 4)
            bool ctrl_fault = (pkt[1] & 0x10) != 0;
            if (ctrl_fault != car.overheat_controller) {
                car.overheat_controller = ctrl_fault;
                changed                 = true;
            }

            // 6. Serial Debug Print
            if (SIF_DEBUG_SERIAL) {
                static uint32_t last_dbg_ms = 0;
                if (millis() - last_dbg_ms > 1000) {
                    last_dbg_ms = millis();
                    Serial.printf("[SIF] Raw: %02X %02X [%02X %02X] %02X %02X %02X %02X %02X %02X %02X %02X | Spd:%u Gear:%c Chg:%d\n",
                        pkt[0], pkt[1], pkt[2], pkt[3], pkt[4], pkt[5],
                        pkt[6], pkt[7], pkt[8], pkt[9], pkt[10], pkt[11],
                        car.speed_kmh, car.gear, car.charger_conn);
                }
            }
        }

        // Stale Signal Watchdog: drop speed to 0 km/h if no SIF packet for > SIF_STALE_TIMEOUT_US
        if (last_pkt_us > 0 && now_us > last_pkt_us && (now_us - last_pkt_us > SIF_STALE_TIMEOUT_US)) {
            if (car.speed_kmh != 0) {
                car.speed_kmh = 0;
                changed       = true;
            }
            if (!fram_online && current_tenths != last_saved_tenths) {
                saveOdometer(current_tenths);
            }
        }
    }

    // Save-on-Stop (NVS fallback mode): persist mileage once stopped for >= 2s
    if (!fram_online && current_tenths != last_saved_tenths &&
        car.speed_kmh == 0 && zero_speed_since_ms != 0 &&
        (millis() - zero_speed_since_ms >= 2000UL)) {
        saveOdometer(current_tenths);
    }

    return changed;
}

void flushOdometer() {
    if (current_tenths != last_saved_tenths) {
        saveOdometer(current_tenths);
    }
}

}
