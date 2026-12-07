#pragma once

#include "Arduino.h"

#define LOG_DEBUG(...)
#define LOG_ERROR(...)
#define LOG_WARN(...)
#define MESHTASTIC_EXCLUDE_I2C 1
#define WIRE_INTERFACES_COUNT 2
#define CARDKB_ADDR 0x5F
#define BBQ10_KB_ADDR 0x1F
#define MPR121_KB_ADDR 0x5A
#define TCA8418_KB_ADDR 0x34
#define KB_BL_PIN 46
#define KB_INT 6
#define ESP_IDF_VERSION 0
#define ESP_IDF_VERSION_VAL(major, minor, patch) ((major) * 10000 + (minor) * 100 + (patch))
