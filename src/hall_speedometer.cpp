#include "hall_speedometer.h"
#include "config.h"
#include "odometer.h"
#include "pins.h"

#include <math.h>
#include <soc/gpio_struct.h>

static_assert(HALL_WHEEL_CIRCUMFERENCE_MM > 0, "HALL_WHEEL_CIRCUMFERENCE_MM must be > 0");
static_assert(HALL_PULSES_PER_REV > 0 && HALL_PULSES_PER_REV <= 32,
              "HALL_PULSES_PER_REV must be in 1..32");

namespace {

portMUX_TYPE hall_mux = portMUX_INITIALIZER_UNLOCKED;

// Validated pulse counter & full-revolution (4-magnet = 360 deg) period ring buffer
uint32_t hall_pulse_count = 0;
uint32_t hall_rejected_glitches = 0;
uint64_t hall_last_pulse_us = 0;
uint32_t hall_period_ring[HALL_PULSES_PER_REV] = {};
uint8_t  hall_ring_head = 0;
uint8_t  hall_ring_count = 0;

// Two-stage ISR state machine: requires >= HALL_MIN_GAP_US continuous inactive gap
// before an active edge, and >= HALL_MIN_PULSE_US active magnet dwell before committing
// the pulse at its exact leading-edge timestamp.
bool     state_is_active = false;
bool     has_candidate_active = false;
uint64_t candidate_active_us = 0;
uint64_t last_inactive_us = 0;

// Main-loop odometer & speed filter state
uint32_t handled_pulses = 0;
uint32_t pulse_accum = 0;
uint32_t mm_permille_remainder = 0;

float    median_buf[3] = {0.0f, 0.0f, 0.0f};
uint8_t  median_head = 0;
uint8_t  median_count = 0;
float    latest_median_kmh = 0.0f;
float    filtered_speed_kmh = 0.0f;
uint64_t last_filter_us = 0;
uint16_t prev_mult_permille = DEFAULT_SPEED_MULTIPLIER_PERMILLE;

inline bool IRAM_ATTR readHallPinFast() {
    if constexpr (HALL_SPEED_PIN < 32) {
        return ((GPIO.in >> HALL_SPEED_PIN) & 0x1U) != 0;
    } else {
        return ((GPIO.in1.val >> (HALL_SPEED_PIN - 32)) & 0x1U) != 0;
    }
}

inline bool IRAM_ATTR isMagnetActiveLevel(bool pin_high) {
    return (HALL_TRIGGER_EDGE == HallTriggerEdge::RISING_EDGE) ? pin_high : !pin_high;
}

void IRAM_ATTR commitPulseLocked(uint64_t edge_us) {
    if (hall_last_pulse_us > 0) {
        if (edge_us <= hall_last_pulse_us) {
            return;
        }
        uint64_t dt = edge_us - hall_last_pulse_us;
        if (dt < HALL_DEBOUNCE_US) {
            hall_rejected_glitches++;
            return;
        }
        uint32_t dt32 = (dt > UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(dt);
        if (dt32 <= HALL_STALE_TIMEOUT_US) {
            hall_period_ring[hall_ring_head] = dt32;
            hall_ring_head = static_cast<uint8_t>((hall_ring_head + 1U) % HALL_PULSES_PER_REV);
            if (hall_ring_count < HALL_PULSES_PER_REV) {
                hall_ring_count++;
            }
        } else {
            // Restart full-revolution window cleanly after a stop > HALL_STALE_TIMEOUT_US
            hall_ring_head = 0;
            hall_ring_count = 0;
        }
    }
    hall_last_pulse_us = edge_us;
    hall_pulse_count++;
}

void IRAM_ATTR onHallChangeISR() {
    uint64_t now = esp_timer_get_time();
    bool is_active = isMagnetActiveLevel(readHallPinFast());

    portENTER_CRITICAL_ISR(&hall_mux);
    if (is_active) {
        if (!state_is_active && !has_candidate_active) {
            bool gap_ok = (last_inactive_us == 0) || ((now - last_inactive_us) >= HALL_MIN_GAP_US);
            if (gap_ok) {
                candidate_active_us = now;
                has_candidate_active = true;
            } else {
                // Reject trailing-edge PC817 slew bounce when magnet is leaving the sensor
                hall_rejected_glitches++;
            }
        }
    } else {
        if (has_candidate_active) {
            if (now >= candidate_active_us && (now - candidate_active_us) >= HALL_MIN_PULSE_US) {
                // Real magnet pass confirmed: commit exact leading-edge timestamp
                commitPulseLocked(candidate_active_us);
                last_inactive_us = now;
            } else {
                // Sub-0.7ms EMI spike or leading-edge threshold chatter -> discard without resetting gap
                hall_rejected_glitches++;
            }
            has_candidate_active = false;
            state_is_active = false;
        } else if (state_is_active) {
            // Pulse was already committed during update() while magnet dwelt over sensor
            state_is_active = false;
            last_inactive_us = now;
        } else if (last_inactive_us != 0 && (now - last_inactive_us) < HALL_MIN_GAP_US) {
            // Restart post-magnet quiet-gap blanking timer if trailing edge bounced
            last_inactive_us = now;
        }
    }
    portEXIT_CRITICAL_ISR(&hall_mux);
}

float median3(float a, float b, float c) {
    if (a > b) { float t = a; a = b; b = t; }
    if (b > c) { b = c; }
    return (a > b) ? a : b;
}

} // namespace

namespace CityElHallSpeedo {

void begin(CityElState &car) {
    pinMode(HALL_SPEED_PIN, INPUT_PULLUP);

    uint64_t now_us = esp_timer_get_time();
    bool currently_active = isMagnetActiveLevel(readHallPinFast());
    portENTER_CRITICAL(&hall_mux);
    state_is_active = currently_active;
    has_candidate_active = false;
    last_inactive_us = currently_active ? 0 : now_us;
    portEXIT_CRITICAL(&hall_mux);

    last_filter_us = now_us;
    prev_mult_permille = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );

    attachInterrupt(digitalPinToInterrupt(HALL_SPEED_PIN), onHallChangeISR, CHANGE);

    uint32_t eff_mm = (HALL_WHEEL_CIRCUMFERENCE_MM * static_cast<uint32_t>(prev_mult_permille) + 500UL) / 1000UL;
    Serial.printf("[HALL] Wheel Hall speedometer ready on GPIO %u (base %lu mm/rev x %u.%03u = %lu mm/rev, %u magnets/rev) | Odo: %lu.%u km\n",
                  HALL_SPEED_PIN,
                  static_cast<unsigned long>(HALL_WHEEL_CIRCUMFERENCE_MM),
                  static_cast<unsigned>(prev_mult_permille / 1000U),
                  static_cast<unsigned>(prev_mult_permille % 1000U),
                  static_cast<unsigned long>(eff_mm),
                  static_cast<unsigned>(HALL_PULSES_PER_REV),
                  static_cast<unsigned long>(car.odometer_km),
                  car.odo_tenths);
}

bool update(CityElState &car) {
    bool changed = false;
    uint64_t now_us = esp_timer_get_time();

    uint16_t mult_pm = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );
    float mult = static_cast<float>(mult_pm) * 0.001f;

    // Rescale filter history immediately when user adjusts Settings -> SPD multiplier
    if (mult_pm != prev_mult_permille && prev_mult_permille > 0) {
        float ratio = static_cast<float>(mult_pm) / static_cast<float>(prev_mult_permille);
        for (uint8_t i = 0; i < 3; i++) {
            median_buf[i] *= ratio;
        }
        latest_median_kmh *= ratio;
        filtered_speed_kmh *= ratio;
        prev_mult_permille = mult_pm;
    }

    uint32_t pulses = 0;
    uint32_t rejected = 0;
    uint64_t last_pulse_us = 0;
    uint64_t sum_period_us = 0;
    uint8_t  ring_count = 0;

    portENTER_CRITICAL(&hall_mux);
    // Commit long low-speed pulses while magnet is still dwelling over the Hall sensor
    if (has_candidate_active) {
        bool is_active = isMagnetActiveLevel(readHallPinFast());
        if (is_active && now_us >= candidate_active_us &&
            (now_us - candidate_active_us) >= HALL_MIN_PULSE_US) {
            commitPulseLocked(candidate_active_us);
            has_candidate_active = false;
            state_is_active = true;
        } else if (!is_active) {
            has_candidate_active = false;
        }
    }

    pulses = hall_pulse_count;
    rejected = hall_rejected_glitches;
    last_pulse_us = hall_last_pulse_us;
    ring_count = hall_ring_count;
    for (uint8_t i = 0; i < ring_count; i++) {
        uint8_t idx = static_cast<uint8_t>((hall_ring_head + HALL_PULSES_PER_REV - 1U - i) % HALL_PULSES_PER_REV);
        sum_period_us += hall_period_ring[idx];
    }
    portEXIT_CRITICAL(&hall_mux);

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

    // 2. Full-revolution (4-magnet = exact 360 deg) speed calculation + 3-sample median + EMA + hysteresis
    float dt_s = (now_us > last_filter_us)
               ? static_cast<float>(now_us - last_filter_us) * 1e-6f
               : 0.0f;
    if (dt_s > 0.5f) dt_s = 0.5f;
    last_filter_us = now_us;

    uint64_t elapsed_us = (last_pulse_us > 0 && now_us >= last_pulse_us)
                        ? (now_us - last_pulse_us)
                        : (HALL_STALE_TIMEOUT_US + 1ULL);

    uint8_t new_spd = 0;
    if (last_pulse_us == 0 || elapsed_us > HALL_STALE_TIMEOUT_US || ring_count == 0 || sum_period_us == 0) {
        if (elapsed_us > HALL_STALE_TIMEOUT_US && ring_count > 0) {
            portENTER_CRITICAL(&hall_mux);
            if (hall_last_pulse_us == last_pulse_us) {
                hall_ring_head = 0;
                hall_ring_count = 0;
            }
            portEXIT_CRITICAL(&hall_mux);
        }
        median_head = 0;
        median_count = 0;
        latest_median_kmh = 0.0f;
        filtered_speed_kmh = 0.0f;
        new_spd = 0;
    } else {
        // Update 3-sample median filter whenever a new magnet pulse arrives.
        // Once ring_count == HALL_PULSES_PER_REV (4), sum_period_us spans an exact 360-degree
        // axle revolution (same physical magnet to itself), cancelling uneven magnet spacing completely.
        if (delta_pulses > 0) {
            float rev_speed_kmh = (static_cast<float>(HALL_WHEEL_CIRCUMFERENCE_MM) * mult *
                                   static_cast<float>(ring_count) * 3600.0f) /
                                  (static_cast<float>(HALL_PULSES_PER_REV) * static_cast<float>(sum_period_us));
            median_buf[median_head] = rev_speed_kmh;
            median_head = static_cast<uint8_t>((median_head + 1U) % 3U);
            if (median_count < 3U) {
                median_count++;
            }
            latest_median_kmh = (median_count == 3U)
                              ? median3(median_buf[0], median_buf[1], median_buf[2])
                              : rev_speed_kmh;
        }

        // Hold steady across wide magnet gaps up to 1.6x average pulse spacing (144 deg vs 90 deg),
        // then decay smoothly and continuously when braking to a stop.
        uint64_t avg_pulse_us = sum_period_us / ring_count;
        uint64_t decay_start_us = (avg_pulse_us * 8ULL) / 5ULL;
        float target_kmh = latest_median_kmh;

        if (elapsed_us > decay_start_us) {
            uint64_t decayed_sum_us = (sum_period_us - avg_pulse_us) + ((elapsed_us * 5ULL) / 8ULL);
            float decay_bound_kmh = (static_cast<float>(HALL_WHEEL_CIRCUMFERENCE_MM) * mult *
                                     static_cast<float>(ring_count) * 3600.0f) /
                                    (static_cast<float>(HALL_PULSES_PER_REV) * static_cast<float>(decayed_sum_us));
            if (decay_bound_kmh < target_kmh) {
                target_kmh = decay_bound_kmh;
            }
        }

        if (filtered_speed_kmh < 0.1f && target_kmh > 0.0f && delta_pulses > 0) {
            filtered_speed_kmh = target_kmh;
        } else {
            float tau_s = HALL_SPEED_EMA_TAU_MS * 0.001f;
            float alpha = (tau_s > 0.001f) ? (1.0f - expf(-dt_s / tau_s)) : 1.0f;
            filtered_speed_kmh += alpha * (target_kmh - filtered_speed_kmh);
        }

        if (filtered_speed_kmh >= 0.5f) {
            float clamped_f = constrain(filtered_speed_kmh, 0.0f, 99.0f);
            float diff = clamped_f - static_cast<float>(car.speed_kmh);
            if (diff >= (0.5f + HALL_SPEED_HYSTERESIS_KMH) ||
                diff <= -(0.5f + HALL_SPEED_HYSTERESIS_KMH)) {
                new_spd = static_cast<uint8_t>(constrain(lroundf(clamped_f), 0L, 99L));
            } else {
                new_spd = car.speed_kmh;
            }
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
            Serial.printf("[HALL] Pulses:%lu Glitches:%lu Win:%u/%u (%llu us) | Filt:%.1f -> Spd:%u km/h | Odo:%lu.%u km\n",
                          static_cast<unsigned long>(pulses),
                          static_cast<unsigned long>(rejected),
                          static_cast<unsigned>(ring_count),
                          static_cast<unsigned>(HALL_PULSES_PER_REV),
                          static_cast<unsigned long long>(sum_period_us),
                          filtered_speed_kmh,
                          car.speed_kmh,
                          static_cast<unsigned long>(car.odometer_km),
                          car.odo_tenths);
        }
    }

    return changed;
}

}
