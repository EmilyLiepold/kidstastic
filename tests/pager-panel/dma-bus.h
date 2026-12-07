#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

// Model the pinned LGFX bus: two rotating buffers, one outstanding SPI transfer,
// and byte-count-dependent reallocations. Pixel data is read only on completion.
template <typename Panel> struct PagerTestBus {
    int requests = 0, allocations = 0, submissions = 0, failRequest = -1, waits = 0;
    bool rejectSlots = false;
    std::array<std::vector<uint16_t>, 2> slots;
    int selected = 0;
    const uint16_t *pending = nullptr;
    int pendingWords = 0;

    PagerTestBus *getPanel() { return this; }
    PagerTestBus *getBus() { return this; }
    uint8_t *getDMABuffer(int bytes)
    {
        selected ^= 1;
        auto &slot = slots[selected];
        assert(!pending || slot.data() != pending);
        const int words = ((bytes + 3) & ~3) / 2;
        if (++requests == failRequest || rejectSlots) {
            std::vector<uint16_t>().swap(slot);
            return nullptr;
        }
        if (int(slot.size()) < words || int(slot.size()) > words + 32) {
            slot = std::vector<uint16_t>(words);
            ++allocations;
        }
        return reinterpret_cast<uint8_t *>(slot.data());
    }
    void finishTransfer()
    {
        if (pending) {
            static_cast<Panel *>(this)->acceptWords(pending, pendingWords);
            pending = nullptr;
        }
    }
    void waitDMA()
    {
        ++waits;
        finishTransfer();
    }
    void writePixelsDMA(const uint16_t *src, int words, bool swap)
    {
        assert(!swap && words > 32 && src == slots[selected].data() && words <= int(slots[selected].size()));
        finishTransfer();
        pending = src;
        pendingWords = words;
        ++submissions;
    }
    void writePixels(const uint16_t *src, int words, bool swap)
    {
        assert(!swap && words > 0);
        if (words > 32) {
            auto *slot = reinterpret_cast<uint16_t *>(getDMABuffer(2 * words));
            if (slot) {
                std::copy_n(src, words, slot);
                writePixelsDMA(slot, words, false);
                return;
            }
        }
        finishTransfer();
        static_cast<Panel *>(this)->acceptWords(src, words);
        ++submissions;
    }
};
