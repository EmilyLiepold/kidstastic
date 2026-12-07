#pragma once

#include "Arduino.h"

inline constexpr uint8_t meshtastic_Config_DeviceConfig_BuzzerMode_ALL_ENABLED = 1;
inline constexpr uint8_t meshtastic_Config_DeviceConfig_BuzzerMode_SYSTEM_ONLY = 2;

struct TestConfig {
    struct {
        uint8_t buzzer_mode = 0;
    } device;
};
inline TestConfig config;

struct TestHapticDriver {
    unsigned starts = 0;
    void setWaveform(uint8_t, uint8_t) {}
    void go() { ++starts; }
};
inline TestHapticDriver drv;
