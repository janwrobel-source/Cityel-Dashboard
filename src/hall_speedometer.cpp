#include "hall_speedometer.h"
#include "config.h"
#include "odometer.h"
#include "pins.h"

static_assert(HALL_WHEEL_CIRCUMFERENCE_MM > 0, "HALL_WHEEL_CIRCUMFERENCE_MM must be > 0");
static_assert(HALL_PULSES_PER_REV > 0, "HALL_PULSES_PER_REV must be > 0");

namespace {

portMUX_TYPE hall_mux = portMUX_INITIALIZER_UNLOCKED;
uint32_t hall_pulse_count = 0;
uint64_t hall_last_pulse_us = 0;
uint32_t hall_last_period_us = 0;

uint32_t handled_pulses = 0;
uint32_t pulse_accum = 0;
uint32_t mm_permille_remainder = 0;

void IRAM_ATTR onHallEdgeISR() {
    uint64_t now = esp_timer_get_time();

    portENTER_CRITICAL_ISR(&hall_mux);
    if (hall_last_pulse_us > 0) {
        uint64_t dt = now - hall_last_pulse_us;
        if (dt < HALL_DEBOUNCE_US) {
            portEXIT_CRITICAL_ISR(&hall_mux);
            return;
        }
        hall_last_period_us = (dt > UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(dt);
    }
    hall_last_pulse_us = now;
    hall_pulse_count++;
    portEXIT_CRITICAL_ISR(&hall_mux);
}

} // namespace

namespace CityElHallSpeedo {

void begin(CityElState &car) {
    pinMode(HALL_SPEED_PIN, INPUT_PULLUP);
    int edge = (HALL_TRIGGER_EDGE == HallTriggerEdge::FALLING_EDGE) ? FALLING : RISING;
    attachInterrupt(digitalPinToInterrupt(HALL_SPEED_PIN), onHallEdgeISR, edge);

    uint16_t mult_pm = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );
    uint32_t eff_mm = (HALL_WHEEL_CIRCUMFERENCE_MM * static_cast<uint32_t>(mult_pm) + 500UL) / 1000UL;
    Serial.printf("[HALL] Wheel Hall speedometer ready on GPIO %u (base %lu mm/rev x %u.%03u = %lu mm/rev, %u pulses/rev) | Odo: %lu.%u km\n",
                  HALL_SPEED_PIN,
                  static_cast<unsigned long>(HALL_WHEEL_CIRCUMFERENCE_MM),
                  static_cast<unsigned>(mult_pm / 1000U),
                  static_cast<unsigned>(mult_pm % 1000U),
                  static_cast<unsigned long>(eff_mm),
                  static_cast<unsigned>(HALL_PULSES_PER_REV),
                  static_cast<unsigned long>(car.odometer_km),
                  car.odo_tenths);
}

bool update(CityElState &car) {
    bool changed = false;
    uint64_t now_us = esp_timer_get_time();

    uint32_t pulses = 0;
    uint64_t last_pulse_us = 0;
    uint32_t period_us = 0;

    portENTER_CRITICAL(&hall_mux);
    pulses = hall_pulse_count;
    last_pulse_us = hall_last_pulse_us;
    period_us = hall_last_period_us;
    portEXIT_CRITICAL(&hall_mux);

    uint16_t mult_pm = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );

    // 1. Exact wheel-rotation distance counting (micrometer remainder carry -> zero rounding drift)
    uint32_t delta_pulses = pulses - handled_pulses;
    handled_pulses = pulses;

    if (delta_pulses > 0) {
        pulse_accum += delta_pulses;
        uint32_t whole_revs = pulse_accum / HALL_PULSES_PER_REV;
        pulse_accum        %= HALL_PULSES_PER_REV;

        if (whole_revs > 0) {
            uint64_t scaled_permille_mm = static_cast<uint64_t>(whole_revs) *
                                          static_cast<uint64_t>(HALL_WHEEL_CIRCUMFERENCE_MM) *
                                          static_cast<uint64_t>(mult_pm) +
                                          static_cast<uint64_t>(mm_permille_remainder);
            uint32_t exact_mm = static_cast<uint32_t>(scaled_permille_mm / 1000ULL);
            mm_permille_remainder = static_cast<uint32_t>(scaled_permille_mm % 1000ULL);
            if (exact_mm > 0 && CityElOdometer::addDistanceMm(car, exact_mm)) {
                changed = true;
            }
        }
    }

    // 2. Speed from pulse period scaled by speed multiplier, with smooth deceleration decay
    uint8_t new_spd = 0;
    if (last_pulse_us > 0 && now_us >= last_pulse_us) {
        uint64_t elapsed_us = now_us - last_pulse_us;
        if (elapsed_us <= HALL_STALE_TIMEOUT_US &&
            period_us > 0 && period_us <= HALL_STALE_TIMEOUT_US) {
            uint64_t effective_period_us = (elapsed_us > period_us) ? elapsed_us : (uint64_t)period_us;
            float mult = static_cast<float>(mult_pm) * 0.001f;
            float speed_f = ((float)HALL_WHEEL_CIRCUMFERENCE_MM * mult * 3600.0f) /
                            ((float)HALL_PULSES_PER_REV * (float)effective_period_us);
            new_spd = (uint8_t)constrain(roundf(speed_f), 0, 99);
        }
    }

    if (new_spd != car.speed_kmh) {
        car.speed_kmh = new_spd;
        changed = true;
    }

    // 3. Serial Debug Print
    if (HALL_DEBUG_SERIAL && (delta_pulses > 0 || car.speed_kmh > 0)) {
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
