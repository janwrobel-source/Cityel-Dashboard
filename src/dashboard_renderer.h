#pragma once

#include <Arduino.h>
#include <GxEPD2_BW.h>
#include "cityel_state.h"
#include "epd_fast_579.h"

using DashboardDisplay = GxEPD2_BW<CityElEpd579, CityElEpd579::HEIGHT>;

void renderDashboard(DashboardDisplay &display, const CityElState &car, bool full_refresh);
void renderDashboardTopBar(DashboardDisplay &display, const CityElState &car);