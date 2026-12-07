#pragma once

#include "Observer.h"

enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_GPIO, ESP_SLEEP_WAKEUP_EXT1 };
inline Observable<void *> notifyLightSleep;
inline Observable<esp_sleep_wakeup_cause_t> notifyLightSleepEnd;
