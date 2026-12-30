#pragma once

#include "cityel_state.h"

namespace CityElSettings {

void begin(CityElState &car);
bool update(CityElState &car);
void close(CityElState &car);
void syncToState(CityElState &car);
void flush();

}
