#pragma once

#include <stdint.h>
#include "cityel_state.h"
#include "config.h"

namespace CityElAudio {

void buildRelayWaveforms(float volume = AUDIO_CLICK_VOLUME);
bool begin(float volume = AUDIO_CLICK_VOLUME);

void setBlinkerSound(BlinkerSound mode);
BlinkerSound getBlinkerSound();
BlinkerSound toggleBlinkerSound();

void setVolumeLevel(uint8_t level);
uint8_t getVolumeLevel();

void playRelayClick(bool is_tick);
void playBlinkerSound(bool is_on);
void updateTurnSignalClicks(const CityElState &car);

void playPowerDownSound();
void waitUntilIdle(uint32_t timeout_ms = 1500);

}
