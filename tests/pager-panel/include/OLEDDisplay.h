#pragma once
#include <cstdint>
#include <vector>

using HW_I2C = int;
using OLEDDISPLAY_GEOMETRY = int;
class OLEDDisplay {
  public:
    virtual ~OLEDDisplay() = default;
    virtual void display() = 0;
    int displayWidth = 480, displayHeight = 222;
    std::vector<uint8_t> frame = std::vector<uint8_t>(displayWidth * ((displayHeight + 7) / 8));
    std::vector<uint8_t> shadow = frame;
    uint8_t *buffer = frame.data();
    uint8_t *buffer_back = shadow.data();
  protected:
    virtual int getBufferOffset() = 0;
    virtual void sendCommand(uint8_t) = 0;
    virtual bool connect() = 0;
};
