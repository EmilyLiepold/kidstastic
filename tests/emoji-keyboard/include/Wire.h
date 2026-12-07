#pragma once

#include "Arduino.h"
#include <cassert>
#include <deque>
void keyFallingEdge();

class TwoWire
{
  public:
    void begin() {}
    void beginTransmission(uint8_t) {}
    void write(uint8_t address) { reg = address; }
    void write(const uint8_t *data, std::size_t len)
    {
        if (len == 2 && data[0] == 0x01) {
            ++configWrites;
            if (!ignoreConfigWrite)
                configRegister = data[1];
        }
        if (len == 2 && data[0] == 0x02 && (data[1] & 1)) {
            keyLatched = false;
            if (data[1] == 3)
                ++irqClears;
            if (keyDuringClear) {
                // The record remains queued even in the worst-case ordering where W1C wins.
                fifo.push_back(keyDuringClear);
                keyDuringClear = 0;
            }
        }
        if (len == 2 && data[0] == 0x02 && data[1] == 0x08) {
            assert(overflow);
            overflow = false;
        }
    }
    uint8_t endTransmission() { return 0; }

    void requestFrom(uint8_t, int)
    {
        ready = true;
        value = 0;
        if (reg == 0x01) {
            value = configRegister;
            ready = !failConfigRead;
        } else if (reg == 0x02) {
            ++statusReads;
            if (failStatusRead) {
                failStatusRead = false;
                ready = false;
                return;
            }
            value = overflow ? 0x08 : 0;
        } else if (reg == 0x03) {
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
    void key(uint8_t raw) {
        fifo.push_back(raw);
        const bool falling = !keyLatched && (configRegister & 1);
        keyLatched = true;
        if (falling)
            keyFallingEdge();
    }
    uint8_t configRegister = 0;
    unsigned configWrites = 0;
    bool ignoreConfigWrite = false, failConfigRead = false, keyLatched = false;
    uint8_t keyDuringClear = 0;
    unsigned countReads = 0;
    unsigned irqClears = 0;
    unsigned statusReads = 0;
    bool overflow = false;
    bool failStatusRead = false;
    bool failCountRead = false;
    bool failEventRead = false;

  private:
    uint8_t reg = 0;
    uint8_t value = 0;
    bool ready = false;
};

extern TwoWire Wire;
extern TwoWire Wire1;
