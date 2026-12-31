#include "front_light.h"
#include "config.h"
#include "pins.h"

#include <Arduino.h>

namespace {

bool pwm_ready = false;
uint16_t last_applied_duty = FRONT_LIGHT_DUTY_OFF;
bool state_initialized = false;

}

namespace CityElFrontLight {

bool begin() {
    pwm_ready = ledcAttach(FRONT_LIGHT_PIN, FRONT_LIGHT_PWM_HZ, FRONT_LIGHT_PWM_BITS);
    if (!pwm_ready) {
        Serial.println("[LIGHT] ERROR: Failed to attach PWM on FRONT_LIGHT_PIN!");
        return false;
    }

    ledcWrite(FRONT_LIGHT_PIN, FRONT_LIGHT_DUTY_OFF);
    state_initialized = false;
    Serial.printf("[LIGHT] Panel Front Light PWM ready on GPIO %u\n", FRONT_LIGHT_PIN);
    return true;
}

void update(const CityElState &car) {
    if (!pwm_ready) return;

    uint8_t level = (car.frontlight_level <= FRONT_LIGHT_MAX_LEVEL)
                  ? car.frontlight_level
                  : DEFAULT_FRONT_LIGHT_LEVEL;
    uint16_t configured_duty = FRONT_LIGHT_LEVEL_DUTY[level];

    // Illuminate LEDs live while adjusting brightness so the user sees exact level even if headlights are off
    bool preview_active = (car.settings_mode == SettingsMode::BRIGHTNESS);
    bool vehicle_lights_on = (car.parking_lights || car.low_beam || car.high_beam);
    uint16_t target_duty = (!car.power_off && (preview_active || vehicle_lights_on))
                         ? configured_duty
                         : FRONT_LIGHT_DUTY_OFF;

    if (!state_initialized || target_duty != last_applied_duty) {
        last_applied_duty = target_duty;
        state_initialized = true;
        ledcWrite(FRONT_LIGHT_PIN, target_duty);
    }
}

}
