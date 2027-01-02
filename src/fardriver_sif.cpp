#include "fardriver_sif.h"
#include "config.h"
#include "odometer.h"
#include "pins.h"

#include <soc/gpio_struct.h>

namespace {

uint64_t last_pkt_us = 0;
uint32_t last_handled_seq = 0;
float last_raw_speed_f = 0.0f;
float prev_scaled_speed_kmh = 0.0f;
uint32_t sif_mm_rem = 0; // Sub-millimeter remainder mod 3600

portMUX_TYPE sif_mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t sif_rx_buf[12];
uint64_t sif_pkt_us = 0;
uint32_t sif_pkt_seq = 0;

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

} // namespace

namespace CityElFarDriver {

void begin(CityElState &car) {
    pinMode(FARD_SIF_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(FARD_SIF_PIN), onEdgeISR, CHANGE);
    Serial.printf("[SIF] FarDriver One-LIN ready on GPIO %u | Odo: %lu.%u km\n",
                  FARD_SIF_PIN, (unsigned long)car.odometer_km, car.odo_tenths);
}

void resetAfterDemo() {
    portENTER_CRITICAL(&sif_mux);
    last_handled_seq = sif_pkt_seq;
    portEXIT_CRITICAL(&sif_mux);
    last_pkt_us = 0;
    last_raw_speed_f = 0.0f;
    prev_scaled_speed_kmh = 0.0f;
    sif_mm_rem = 0;
}

bool update(CityElState &car) {
    bool changed = false;
    uint64_t now_us = esp_timer_get_time();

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

    uint16_t mult_pm = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );
    float mult = static_cast<float>(mult_pm) * 0.001f;

    if (has_new_pkt) {
        last_handled_seq = seq;

        // 1. Decode Speed (Bytes 7 & 8 Big-Endian) and apply user speed multiplier
        uint16_t raw_spd = ((uint16_t)pkt[7] << 8) | pkt[8];
        last_raw_speed_f = (float)raw_spd / FARD_SPEED_DIVISOR;
        float speed_f    = last_raw_speed_f * mult;
        uint8_t new_spd  = (uint8_t)constrain(roundf(speed_f), 0, 99);

        // 2. Trapezoidal Odometer Integration using exact float speeds & sub-mm remainder carry
        if (last_pkt_us > 0 && pkt_us > last_pkt_us) {
            uint64_t dt_us = pkt_us - last_pkt_us;
            if (dt_us < 500000ULL) {
                float avg_kmh = 0.5f * (prev_scaled_speed_kmh + speed_f);
                uint64_t scaled_mm_x3600 = static_cast<uint64_t>(roundf(avg_kmh * static_cast<float>(dt_us))) +
                                           static_cast<uint64_t>(sif_mm_rem);
                uint32_t delta_mm = static_cast<uint32_t>(scaled_mm_x3600 / 3600ULL);
                sif_mm_rem        = static_cast<uint32_t>(scaled_mm_x3600 % 3600ULL);
                if (delta_mm > 0 && CityElOdometer::addDistanceMm(car, delta_mm)) {
                    changed = true;
                }
            }
        }
        prev_scaled_speed_kmh = speed_f;
        last_pkt_us = pkt_us;

        if (new_spd != car.speed_kmh) {
            car.speed_kmh = new_spd;
            changed       = true;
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

    // 7. Stale Signal Watchdog: drop speed to 0 km/h if no SIF packet for > SIF_STALE_TIMEOUT_US
    if (last_pkt_us > 0 && now_us > last_pkt_us && (now_us - last_pkt_us > SIF_STALE_TIMEOUT_US)) {
        last_raw_speed_f = 0.0f;
        prev_scaled_speed_kmh = 0.0f;
        if (car.speed_kmh != 0) {
            car.speed_kmh = 0;
            changed       = true;
        }
        CityElOdometer::flush();
    } else if (!has_new_pkt && last_pkt_us > 0) {
        // Reflect live Settings -> SPEED multiplier tweaks immediately between SIF frames
        uint8_t rescaled_spd = (uint8_t)constrain(roundf(last_raw_speed_f * mult), 0, 99);
        if (rescaled_spd != car.speed_kmh) {
            car.speed_kmh = rescaled_spd;
            changed       = true;
        }
    }

    return changed;
}

}
