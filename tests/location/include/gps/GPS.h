#pragma once

#include "gps/FamilyGpsFix.h"

uint32_t getFamilyGpsTime();
void setFamilyGpsTracking(bool tracking, bool continuous = true);
