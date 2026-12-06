#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
class Print
{
  public:
    virtual size_t write(uint8_t) { return 1; }
};
