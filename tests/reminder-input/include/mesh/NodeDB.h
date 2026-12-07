#pragma once

#include "Arduino.h"
#include "sleep.h"

#define LOG_DEBUG(...)
#define LOG_INFO(...)
#define LOG_WARN(...)

inline struct {
    struct { bool enabled = true; } external_notification;
    struct {
        bool updown1_enabled = true;
        uint8_t inputbroker_pin_a = 40;
        uint8_t inputbroker_pin_b = 41;
        uint8_t inputbroker_pin_press = 7;
        int inputbroker_event_cw = 28;
        int inputbroker_event_ccw = 29;
        int inputbroker_event_press = 10;
    } canned_message;
} moduleConfig;
