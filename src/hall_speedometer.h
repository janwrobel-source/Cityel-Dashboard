#pragma once

#include <Arduino.h>
#include "cityel_state.h"

namespace CityElHallSpeedo {

void begin(CityElState &car);
bool update(CityElState &car);
void resetAfterDemo();

}
