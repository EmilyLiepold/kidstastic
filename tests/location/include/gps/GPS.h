#pragma once

#include <cstdint>

bool getFamilyGpsFix(int32_t &latitude, int32_t &longitude, uint32_t &utc, bool *stale = nullptr);
uint32_t getFamilyGpsTime();
void setFamilyGpsTracking(bool tracking);
