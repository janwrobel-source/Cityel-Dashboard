#pragma once

#include <Arduino.h>
#include "cityel_state.h"

namespace CityElOdometer {

void begin(CityElState &car);
bool addDistanceMm(CityElState &car, uint32_t delta_mm);
void updateSaveOnStop(const CityElState &car);
void flush();
void syncToState(CityElState &car);

}
