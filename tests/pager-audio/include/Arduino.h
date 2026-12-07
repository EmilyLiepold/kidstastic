#pragma once
#include <cstddef>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define memcpy_P std::memcpy
#define strlen_P std::strlen
#define strncpy_P std::strncpy
void delay(unsigned long);
uint32_t millis();
void yield();
class Print
{
  public:
    virtual size_t write(uint8_t) { return 1; }
    void printf(const char *, ...) {}
    void println(const char *) {}
};
