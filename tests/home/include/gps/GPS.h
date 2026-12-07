#pragma once

#include "gps/FamilyGpsFix.h"

FamilyGpsAvailability getFamilyGpsAvailability(uint32_t *ageMs = nullptr);
bool getFamilyGpsFix(int32_t &latitudeI, int32_t &longitudeI, uint32_t &unixTime, bool *stale = nullptr);
uint32_t getFamilyGpsTime();
