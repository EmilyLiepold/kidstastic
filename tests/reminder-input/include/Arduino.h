#pragma once

#include <cstdint>
#include <cstdlib>

inline constexpr int INPUT = 0;
inline constexpr int INPUT_PULLUP = 2;
inline constexpr int HIGH = 1;
inline constexpr int LOW = 0;
inline constexpr int CHANGE = 3;

using QueueHandle_t = void *;
using TaskHandle_t = void *;

uint32_t millis();
int digitalRead(uint8_t pin);
void digitalWrite(uint8_t pin, int value);
void attachInterrupt(uint8_t pin, void (*handler)(), int mode);
void detachInterrupt(uint8_t pin);
inline void pinMode(uint8_t, int) {}
