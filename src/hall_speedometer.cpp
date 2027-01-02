#include "hall_speedometer.h"
#include "config.h"
#include "odometer.h"
#include "pins.h"

#include <math.h>
#include <soc/gpio_struct.h>

// ============================================================================
// WHEEL HALL-EFFECT SPEEDOMETER & EXACT PULSE ODOMETER
// ============================================================================
// Signal chain (4 axle magnets -> harness J3-3 / J5 -> PC817 opto -> GPIO 15):
//
//   Magnet active:       +---------+                     +---------+
//                        | >=0.7ms |   >=3.5ms quiet     | >=0.7ms |
//   Inactive:    --------+         +---------------------+         +------
//                        ^         ^                     ^
//                candidate_us   trailing            next valid
//                (exact timestamp)                  leading edge (>=10ms after prev)
//
// Pipeline overview:
//   1. ISR Gate (`PulseGateState`): rejects <0.7 ms EMI spikes and <3.5 ms PC817
//      trailing-edge slew bounce, recording each confirmed magnet pass at its
//      exact leading-edge timestamp (`candidate_active_us`).
//   2. Odometer (`advanceOdometerFromPulses`): converts every validated magnet
//      pass directly into integer millimeters with 64-bit remainder carry
//      (zero rounding drift and zero sub-revolution pulses lost at power-off).
//   3. Speed Filter (`updateFilteredSpeedKmh`): sums up to 4 magnet intervals
//      (an exact 360-degree axle rotation, cancelling uneven magnet angles),
//      smooths via a 3-sample median + 250 ms EMA, bounds overdue pulses by one
//      worst-case (1.6x = 144 deg) magnet gap for crisp stop decay, and applies
//      uniform +/-0.25 km/h display hysteresis (`quantizeSpeedWithHysteresis`).
// ============================================================================

static_assert(HALL_WHEEL_CIRCUMFERENCE_MM > 0, "HALL_WHEEL_CIRCUMFERENCE_MM must be > 0");
static_assert(HALL_PULSES_PER_REV > 0 && HALL_PULSES_PER_REV <= 32,
              "HALL_PULSES_PER_REV must be in 1..32");

namespace {

enum class PulseGateState : uint8_t {
    WAITING_FOR_MAGNET, // Inactive; requires >= HALL_MIN_GAP_US quiet gap before accepting an edge
    VERIFYING_DWELL,    // Leading edge seen at candidate_active_us; verifying >= HALL_MIN_PULSE_US
    MAGNET_COMMITTED    // Long low-speed pulse already committed while magnet dwells over sensor
};

// Shared between GPIO ISR and main loop — MUST only be accessed inside `hall_mux`
struct HallIsrState {
    PulseGateState gate_state          = PulseGateState::WAITING_FOR_MAGNET;
    uint64_t       candidate_active_us = 0;
    uint64_t       last_inactive_us    = 0;

    uint32_t       pulse_count         = 0;
    uint32_t       rejected_glitches   = 0;
    uint64_t       last_pulse_us       = 0;
    uint32_t       period_ring[HALL_PULSES_PER_REV] = {};
    uint8_t        ring_head           = 0;
    uint8_t        ring_count          = 0;
};

// Atomic value copy extracted from `HallIsrState` once per main-loop `update()`
struct HallSnapshot {
    uint32_t pulse_count       = 0;
    uint32_t rejected_glitches = 0;
    uint64_t last_pulse_us     = 0;
    uint64_t sum_period_us     = 0;
    uint8_t  ring_count        = 0;
};

// Owned exclusively by the main loop — never touched by the ISR
struct HallFilterState {
    uint32_t handled_pulses        = 0;
    uint32_t mm_permille_pulse_rem = 0; // Sub-millimeter remainder mod (1000 * HALL_PULSES_PER_REV)

    float    median_buf[3]         = {0.0f, 0.0f, 0.0f};
    uint8_t  median_head           = 0;
    uint8_t  median_count          = 0;
    float    latest_median_kmh     = 0.0f;
    float    filtered_kmh          = 0.0f;
    uint64_t last_update_us        = 0;
    uint16_t prev_mult_permille    = DEFAULT_SPEED_MULTIPLIER_PERMILLE;
};

portMUX_TYPE    hall_mux = portMUX_INITIALIZER_UNLOCKED;
HallIsrState    isr;
HallFilterState filter;

// ----------------------------------------------------------------------------
// Low-Level GPIO & Physics Helpers
// ----------------------------------------------------------------------------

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

// Unit algebra: 1 mm / 1 us = 1000 m/s = 3600 km/h
inline float mmPerUsToKmh(float distance_mm, float duration_us) {
    return (duration_us > 0.0f) ? ((distance_mm * 3600.0f) / duration_us) : 0.0f;
}

float median3(float a, float b, float c) {
    if (a > b) { float t = a; a = b; b = t; }
    if (b > c) { b = c; }
    return (a > b) ? a : b;
}

// ----------------------------------------------------------------------------
// Stage 1: ISR Pulse Gate & Full-Revolution Period Ring
// ----------------------------------------------------------------------------

void IRAM_ATTR commitPulseLocked(uint64_t edge_us) {
    if (isr.last_pulse_us > 0) {
        if (edge_us <= isr.last_pulse_us) {
            return;
        }
        uint64_t dt = edge_us - isr.last_pulse_us;
        if (dt < HALL_DEBOUNCE_US) {
            isr.rejected_glitches++;
            return;
        }
        uint32_t dt32 = (dt > UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(dt);
        if (dt32 <= HALL_STALE_TIMEOUT_US) {
            isr.period_ring[isr.ring_head] = dt32;
            isr.ring_head = static_cast<uint8_t>((isr.ring_head + 1U) % HALL_PULSES_PER_REV);
            if (isr.ring_count < HALL_PULSES_PER_REV) {
                isr.ring_count++;
            }
        } else {
            // Restart full-revolution window cleanly after a stop > HALL_STALE_TIMEOUT_US
            isr.ring_head  = 0;
            isr.ring_count = 0;
        }
    }
    isr.last_pulse_us = edge_us;
    isr.pulse_count++;
}

void IRAM_ATTR onHallChangeISR() {
    uint64_t now = esp_timer_get_time();
    bool is_active = isMagnetActiveLevel(readHallPinFast());

    portENTER_CRITICAL_ISR(&hall_mux);
    if (is_active) {
        if (isr.gate_state == PulseGateState::WAITING_FOR_MAGNET) {
            bool quiet_gap_ok = (isr.last_inactive_us == 0) ||
                                ((now - isr.last_inactive_us) >= HALL_MIN_GAP_US);
            if (quiet_gap_ok) {
                isr.candidate_active_us = now;
                isr.gate_state = PulseGateState::VERIFYING_DWELL;
            } else {
                // Reject trailing-edge PC817 slew bounce as magnet leaves the sensor
                isr.rejected_glitches++;
            }
        }
    } else {
        switch (isr.gate_state) {
            case PulseGateState::VERIFYING_DWELL:
                if (now >= isr.candidate_active_us &&
                    (now - isr.candidate_active_us) >= HALL_MIN_PULSE_US) {
                    commitPulseLocked(isr.candidate_active_us);
                    isr.last_inactive_us = now;
                } else {
                    // Sub-0.7ms EMI spike or threshold chatter -> discard without resetting quiet gap
                    isr.rejected_glitches++;
                }
                isr.gate_state = PulseGateState::WAITING_FOR_MAGNET;
                break;

            case PulseGateState::MAGNET_COMMITTED:
                // Pulse was already committed by pollIsrSnapshot() during a long low-speed dwell
                isr.last_inactive_us = now;
                isr.gate_state = PulseGateState::WAITING_FOR_MAGNET;
                break;

            case PulseGateState::WAITING_FOR_MAGNET:
                // Restart post-magnet quiet-gap blanking timer if trailing edge bounced again
                if (isr.last_inactive_us != 0 && (now - isr.last_inactive_us) < HALL_MIN_GAP_US) {
                    isr.last_inactive_us = now;
                }
                break;
        }
    }
    portEXIT_CRITICAL_ISR(&hall_mux);
}

HallSnapshot pollIsrSnapshot(uint64_t now_us) {
    HallSnapshot snap;

    portENTER_CRITICAL(&hall_mux);
    // At very low speed (or stopping onto a magnet), commit once dwell exceeds 0.7 ms
    // without waiting for the trailing edge to leave the sensor.
    if (isr.gate_state == PulseGateState::VERIFYING_DWELL) {
        bool is_active = isMagnetActiveLevel(readHallPinFast());
        if (is_active && now_us >= isr.candidate_active_us &&
            (now_us - isr.candidate_active_us) >= HALL_MIN_PULSE_US) {
            commitPulseLocked(isr.candidate_active_us);
            isr.gate_state = PulseGateState::MAGNET_COMMITTED;
        } else if (!is_active) {
            isr.last_inactive_us = now_us;
            isr.gate_state = PulseGateState::WAITING_FOR_MAGNET;
        }
    }

    snap.pulse_count       = isr.pulse_count;
    snap.rejected_glitches = isr.rejected_glitches;
    snap.last_pulse_us     = isr.last_pulse_us;
    snap.ring_count        = isr.ring_count;
    for (uint8_t i = 0; i < isr.ring_count; i++) {
        uint8_t idx = static_cast<uint8_t>(
            (isr.ring_head + HALL_PULSES_PER_REV - 1U - i) % HALL_PULSES_PER_REV
        );
        snap.sum_period_us += isr.period_ring[idx];
    }
    portEXIT_CRITICAL(&hall_mux);

    return snap;
}

void clearIsrPeriodWindowIfIdle(uint64_t expected_last_pulse_us) {
    portENTER_CRITICAL(&hall_mux);
    if (isr.last_pulse_us == expected_last_pulse_us) {
        isr.ring_head  = 0;
        isr.ring_count = 0;
    }
    portEXIT_CRITICAL(&hall_mux);
}

// ----------------------------------------------------------------------------
// Stage 2: Exact Per-Pulse Odometer Accumulation
// ----------------------------------------------------------------------------

bool advanceOdometerFromPulses(CityElState &car, uint32_t delta_pulses, uint16_t mult_pm) {
    if (delta_pulses == 0) {
        return false;
    }

    // Distance per pulse = (HALL_WHEEL_CIRCUMFERENCE_MM * mult_pm) / (1000 * HALL_PULSES_PER_REV)
    constexpr uint64_t kDenom = 1000ULL * static_cast<uint64_t>(HALL_PULSES_PER_REV);
    uint64_t numer = static_cast<uint64_t>(delta_pulses) *
                     static_cast<uint64_t>(HALL_WHEEL_CIRCUMFERENCE_MM) *
                     static_cast<uint64_t>(mult_pm) +
                     static_cast<uint64_t>(filter.mm_permille_pulse_rem);

    uint32_t exact_mm            = static_cast<uint32_t>(numer / kDenom);
    filter.mm_permille_pulse_rem = static_cast<uint32_t>(numer % kDenom);

    return (exact_mm > 0) && CityElOdometer::addDistanceMm(car, exact_mm);
}

// ----------------------------------------------------------------------------
// Stage 3: Speed Filtering, Overdue-Pulse Decay & Uniform Display Hysteresis
// ----------------------------------------------------------------------------

void rescaleFilterOnMultiplierChange(uint16_t mult_pm) {
    if (mult_pm == filter.prev_mult_permille || filter.prev_mult_permille == 0) {
        return;
    }
    float ratio = static_cast<float>(mult_pm) / static_cast<float>(filter.prev_mult_permille);
    for (uint8_t i = 0; i < 3; i++) {
        filter.median_buf[i] *= ratio;
    }
    filter.latest_median_kmh *= ratio;
    filter.filtered_kmh      *= ratio;
    filter.prev_mult_permille = mult_pm;
}

void resetSpeedFilter() {
    filter.median_head       = 0;
    filter.median_count      = 0;
    filter.latest_median_kmh = 0.0f;
    filter.filtered_kmh      = 0.0f;
}

void pushSpeedToMedian(float rev_speed_kmh, uint32_t new_pulses) {
    uint32_t pushes = (new_pulses > 3U) ? 3U : new_pulses;
    for (uint32_t i = 0; i < pushes; i++) {
        filter.median_buf[filter.median_head] = rev_speed_kmh;
        filter.median_head = static_cast<uint8_t>((filter.median_head + 1U) % 3U);
        if (filter.median_count < 3U) {
            filter.median_count++;
        }
    }

    if (filter.median_count == 1U) {
        filter.latest_median_kmh = rev_speed_kmh;
    } else if (filter.median_count == 2U) {
        // Average first 2 post-stop samples for a monotonic ramp without a 3rd-pulse step-back
        filter.latest_median_kmh = 0.5f * (filter.median_buf[0] + filter.median_buf[1]);
    } else {
        filter.latest_median_kmh = median3(
            filter.median_buf[0], filter.median_buf[1], filter.median_buf[2]
        );
    }
}

void updateFilteredSpeedKmh(const HallSnapshot &snap, uint32_t delta_pulses,
                            float wheel_circ_mm, uint64_t elapsed_us, float dt_s) {
    // 1. Recompute revolution-window speed whenever new magnet pulses arrive.
    //    Once ring_count == 4, sum_period_us spans an exact 360-deg axle rotation
    //    (same physical magnet back to itself), cancelling magnet angle errors.
    if (delta_pulses > 0) {
        float window_distance_mm = (wheel_circ_mm * static_cast<float>(snap.ring_count)) /
                                   static_cast<float>(HALL_PULSES_PER_REV);
        float rev_speed_kmh = mmPerUsToKmh(window_distance_mm, static_cast<float>(snap.sum_period_us));
        pushSpeedToMedian(rev_speed_kmh, delta_pulses);
    }

    // 2. Hold steady across wide magnet gaps up to HALL_MAX_GAP_RATIO (1.6x = 144 deg),
    //    then bound speed continuously by one worst-case magnet gap / elapsed_us.
    uint64_t avg_pulse_us   = snap.sum_period_us / snap.ring_count;
    uint64_t decay_start_us = static_cast<uint64_t>(
        static_cast<float>(avg_pulse_us) * HALL_MAX_GAP_RATIO
    );
    float target_kmh    = filter.latest_median_kmh;
    bool  pulse_overdue = (elapsed_us > decay_start_us);

    if (pulse_overdue) {
        float max_single_gap_mm = (wheel_circ_mm * HALL_MAX_GAP_RATIO) /
                                  static_cast<float>(HALL_PULSES_PER_REV);
        float decay_bound_kmh = mmPerUsToKmh(max_single_gap_mm, static_cast<float>(elapsed_us));
        if (decay_bound_kmh < target_kmh) {
            target_kmh = decay_bound_kmh;
        }
    }

    // 3. Seed immediately from rest; follow overdue 1/t stop-decay directly; otherwise apply EMA
    if (filter.filtered_kmh < 0.1f && target_kmh > 0.0f && delta_pulses > 0) {
        filter.filtered_kmh = target_kmh;
    } else if (pulse_overdue && target_kmh < filter.filtered_kmh) {
        filter.filtered_kmh = target_kmh;
    } else {
        float tau_s = HALL_SPEED_EMA_TAU_MS * 0.001f;
        float alpha = (tau_s > 0.001f) ? (1.0f - expf(-dt_s / tau_s)) : 1.0f;
        filter.filtered_kmh += alpha * (target_kmh - filter.filtered_kmh);
    }
}

uint8_t quantizeSpeedWithHysteresis(float filtered_kmh, uint8_t current_kmh) {
    float clamped   = constrain(filtered_kmh, 0.0f, 99.0f);
    float threshold = 0.5f + HALL_SPEED_HYSTERESIS_KMH; // +/-0.75 km/h deadband around current integer
    float diff      = clamped - static_cast<float>(current_kmh);
    if (diff >= threshold || diff <= -threshold) {
        return static_cast<uint8_t>(constrain(lroundf(clamped), 0L, 99L));
    }
    return current_kmh;
}

} // namespace

// ============================================================================
// PUBLIC API
// ============================================================================

namespace CityElHallSpeedo {

void begin(CityElState &car) {
    pinMode(HALL_SPEED_PIN, INPUT_PULLUP);

    uint64_t now_us = esp_timer_get_time();
    bool currently_active = isMagnetActiveLevel(readHallPinFast());

    portENTER_CRITICAL(&hall_mux);
    isr.gate_state       = currently_active
                         ? PulseGateState::MAGNET_COMMITTED
                         : PulseGateState::WAITING_FOR_MAGNET;
    isr.last_inactive_us = currently_active ? 0 : now_us;
    portEXIT_CRITICAL(&hall_mux);

    filter.last_update_us     = now_us;
    filter.prev_mult_permille = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );

    attachInterrupt(digitalPinToInterrupt(HALL_SPEED_PIN), onHallChangeISR, CHANGE);

    uint32_t eff_mm = (HALL_WHEEL_CIRCUMFERENCE_MM *
                       static_cast<uint32_t>(filter.prev_mult_permille) + 500UL) / 1000UL;
    Serial.printf("[HALL] Wheel Hall speedometer ready on GPIO %u (base %lu mm/rev x %u.%03u = %lu mm/rev, %u magnets/rev) | Odo: %lu.%u km\n",
                  HALL_SPEED_PIN,
                  static_cast<unsigned long>(HALL_WHEEL_CIRCUMFERENCE_MM),
                  static_cast<unsigned>(filter.prev_mult_permille / 1000U),
                  static_cast<unsigned>(filter.prev_mult_permille % 1000U),
                  static_cast<unsigned long>(eff_mm),
                  static_cast<unsigned>(HALL_PULSES_PER_REV),
                  static_cast<unsigned long>(car.odometer_km),
                  car.odo_tenths);
}

void resetAfterDemo() {
    uint64_t now_us = esp_timer_get_time();
    uint32_t current_pulses = 0;

    portENTER_CRITICAL(&hall_mux);
    current_pulses    = isr.pulse_count;
    isr.last_pulse_us = 0;
    isr.ring_head     = 0;
    isr.ring_count    = 0;
    portEXIT_CRITICAL(&hall_mux);

    filter.handled_pulses = current_pulses;
    filter.last_update_us = now_us;
    resetSpeedFilter();
}

bool update(CityElState &car) {
    bool changed = false;
    uint64_t now_us = esp_timer_get_time();

    uint16_t mult_pm = constrain(
        car.speed_multiplier_permille,
        SPEED_MULTIPLIER_PERMILLE_MIN,
        SPEED_MULTIPLIER_PERMILLE_MAX
    );
    float wheel_circ_mm = static_cast<float>(HALL_WHEEL_CIRCUMFERENCE_MM) *
                          (static_cast<float>(mult_pm) * 0.001f);

    rescaleFilterOnMultiplierChange(mult_pm);

    // 1. Snapshot validated ISR pulse count & 4-magnet period ring
    HallSnapshot snap = pollIsrSnapshot(now_us);
    uint32_t delta_pulses = snap.pulse_count - filter.handled_pulses;
    filter.handled_pulses = snap.pulse_count;

    // 2. Advance odometer strictly from physical magnet passes
    if (advanceOdometerFromPulses(car, delta_pulses, mult_pm)) {
        changed = true;
    }

    // 3. Compute filtered display speed (or zero cleanly once stopped > HALL_STALE_TIMEOUT_US)
    float dt_s = (now_us > filter.last_update_us)
               ? static_cast<float>(now_us - filter.last_update_us) * 1e-6f
               : 0.0f;
    if (dt_s > 0.5f) dt_s = 0.5f;
    filter.last_update_us = now_us;

    uint64_t elapsed_us = (snap.last_pulse_us > 0 && now_us >= snap.last_pulse_us)
                        ? (now_us - snap.last_pulse_us)
                        : (HALL_STALE_TIMEOUT_US + 1ULL);

    uint8_t new_spd = 0;
    bool is_stale = (snap.last_pulse_us == 0) ||
                    (elapsed_us > HALL_STALE_TIMEOUT_US) ||
                    (snap.ring_count == 0) ||
                    (snap.sum_period_us == 0);

    if (is_stale) {
        if (elapsed_us > HALL_STALE_TIMEOUT_US && snap.ring_count > 0) {
            clearIsrPeriodWindowIfIdle(snap.last_pulse_us);
        }
        resetSpeedFilter();
        new_spd = 0;
    } else {
        updateFilteredSpeedKmh(snap, delta_pulses, wheel_circ_mm, elapsed_us, dt_s);
        new_spd = quantizeSpeedWithHysteresis(filter.filtered_kmh, car.speed_kmh);
    }

    if (new_spd != car.speed_kmh) {
        car.speed_kmh = new_spd;
        changed = true;
    }

    // 4. Periodic Serial Diagnostic Summary
    if (HALL_DEBUG_SERIAL && (delta_pulses > 0 || car.speed_kmh > 0)) {
        static uint32_t last_dbg_ms = 0;
        if (millis() - last_dbg_ms > 1000) {
            last_dbg_ms = millis();
            Serial.printf("[HALL] Pulses:%lu Glitches:%lu Win:%u/%u (%llu us) | Filt:%.1f -> Spd:%u km/h | Odo:%lu.%u km\n",
                          static_cast<unsigned long>(snap.pulse_count),
                          static_cast<unsigned long>(snap.rejected_glitches),
                          static_cast<unsigned>(snap.ring_count),
                          static_cast<unsigned>(HALL_PULSES_PER_REV),
                          static_cast<unsigned long long>(snap.sum_period_us),
                          filter.filtered_kmh,
                          car.speed_kmh,
                          static_cast<unsigned long>(car.odometer_km),
                          car.odo_tenths);
        }
    }

    return changed;
}

} // namespace CityElHallSpeedo
