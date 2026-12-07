#pragma once

#include "Arduino.h"
#include <deque>

class TwoWire
{
  public:
    void begin() {}
    void beginTransmission(uint8_t) {}
    void write(uint8_t address) { reg = address; }
    void write(const uint8_t *data, std::size_t len)
    {
        if (len == 2 && data[0] == 0x02 && data[1] == 3)
            ++irqClears;
    }
    uint8_t endTransmission() { return 0; }

    void requestFrom(uint8_t, int)
    {
        ready = true;
        value = 0;
        if (reg == 0x03) {
            ++countReads;
            if (failCountRead) {
                ready = false;
                failCountRead = false;
                return;
            }
            value = static_cast<uint8_t>(fifo.size());
        } else if (reg == 0x04 && !fifo.empty()) {
            if (failEventRead) {
                ready = false;
                failEventRead = false;
                return;
            }
            value = fifo.front();
            fifo.pop_front();
        }
    }

    int available() const { return ready; }
    uint8_t read()
    {
        ready = false;
        return value;
    }

    std::deque<uint8_t> fifo;
    unsigned countReads = 0;
    unsigned irqClears = 0;
    bool failCountRead = false;
    bool failEventRead = false;

  private:
    uint8_t reg = 0;
    uint8_t value = 0;
    bool ready = false;
};

extern TwoWire Wire;
extern TwoWire Wire1;
