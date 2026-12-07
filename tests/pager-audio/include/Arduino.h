#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define memcpy_P std::memcpy
#define strlen_P std::strlen
void delay(unsigned long);
class Print
{
  public:
    virtual size_t write(uint8_t) { return 1; }
    void printf(const char *, ...) {}
    void println(const char *) {}
};
