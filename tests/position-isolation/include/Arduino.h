#pragma once
#include <cmath>
#include <cstdint>

using byte = unsigned char;
constexpr double TWO_PI = 6.2831853071795864769;
inline double radians(double degrees) { return degrees * TWO_PI / 360.0; }
inline double degrees(double radians) { return radians * 360.0 / TWO_PI; }
template <typename T> constexpr T sq(T value) { return value * value; }
unsigned long millis();
