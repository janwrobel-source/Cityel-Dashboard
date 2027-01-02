#pragma once

#include <stdint.h>
#include "cityel_state.h"
#include "config.h"

namespace CityElAudio {

const char *blinkerSoundName(BlinkerSound mode);

void buildRelayWaveforms(float volume = AUDIO_CLICK_VOLUME);
bool begin(float volume = AUDIO_CLICK_VOLUME);

void setBlinkerSound(BlinkerSound mode);
BlinkerSound getBlinkerSound();
BlinkerSound stepBlinkerSound(int8_t direction);
BlinkerSound toggleBlinkerSound();

void setVolumeLevel(uint8_t level);
uint8_t getVolumeLevel();

void playRelayClick(bool is_tick);
void playBlinkerSound(bool is_on, bool preview_flair = false);
void updateTurnSignalClicks(const CityElState &car);

void playStartupSound();
void playPowerDownSound(bool uninterruptible = true);
void waitUntilIdle(uint32_t timeout_ms = 1500);

}
