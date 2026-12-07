#pragma once
#include <cassert>
#include "mock-display.h"

class TFTDisplay : public OLEDDisplay {
  public:
    explicit TFTDisplay(bool halfwordOffset = false) : drawOffset(halfwordOffset ? 1 : 2) {}
    // Each native page must fully paint a buffer with unrelated prior contents.
    uint16_t *familyDrawBuffer() { return drawing.data() + drawOffset; }
    void finishFamilyFrame() {
        usesFamilyFrame = true;
        assert(drawing.front() == 0x5aeb && drawing.back() == 0x5aeb);
        auto *first = familyDrawBuffer();
        std::transform(first, first + pixels.size(), pixels.begin(), [](uint16_t word) { return __builtin_bswap16(word); });
        std::fill(drawing.begin(), drawing.end(), 0x5aeb);
    }
    bool usesFamilyFrame = false;
  private:
    size_t drawOffset;
    std::vector<uint16_t> drawing = std::vector<uint16_t>(getWidth() * getHeight() + 3, 0x5aeb);
};
