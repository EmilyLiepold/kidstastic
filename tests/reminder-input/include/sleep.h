#pragma once

#include "Observer.h"

enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_TIMER };
inline Observable<void *> notifyLightSleep;
inline Observable<esp_sleep_wakeup_cause_t> notifyLightSleepEnd;
