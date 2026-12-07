#pragma once

#include "graphics/PagerFamilyDisplayDiff.h"
#include "../pager-panel/dma-bus.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

// Model the LovyanGFX clip window, source stride and byte order used by TFTDisplay.
struct TestPanel : PagerTestBus<TestPanel> {
    static constexpr int width = 480, height = 222;
    std::vector<uint16_t> pixels = std::vector<uint16_t>(width * height);
    std::array<int32_t, 4> clip{0, 0, width, height};
    size_t bytes = 0;
    size_t writes = 0;
    bool swap = false;
    void setSwapBytes(bool value) { swap = value; }
    bool getSwapBytes() const { return swap; }
    void getClipRect(int32_t *x, int32_t *y, int32_t *w, int32_t *h) const {
        *x = clip[0];
        *y = clip[1];
        *w = clip[2];
        *h = clip[3];
    }
    void setClipRect(int32_t x, int32_t y, int32_t w, int32_t h) {
        assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= width && y + h <= height);
        clip = {x, y, w, h};
    }
    bool writing = false;
    int writeX = 0, writeY = 0, writeWidth = 0, writeEnd = 0;
    void startWrite() { assert(!writing); writing = true; }
    void setAddrWindow(int x, int y, int w, int h) {
        assert(writing && w > 0 && h > 0 && x >= clip[0] && x + w <= clip[0] + clip[2]);
        assert(y >= clip[1] && y + h <= clip[1] + clip[3]);
        writeX = x;
        writeY = y;
        writeEnd = y + h;
        writeWidth = w;
        ++writes;
    }
    void acceptWords(const uint16_t *words, int count) {
        assert(writing && count % writeWidth == 0 && writeY + count / writeWidth <= writeEnd);
        for (int i = 0; i < count; i += writeWidth)
            std::copy_n(words + i, writeWidth, pixels.data() + writeY++ * width + writeX);
        bytes += count * sizeof(*words);
    }
    void endWrite() { finishTransfer(); assert(writing && writeY == writeEnd); writing = false; }
};

struct DisplayReplay {
    TestPanel panel;
    std::vector<uint16_t> previous = panel.pixels;
    size_t stripBytes = 0;
    size_t frames = 0;
    bool force = true;
    void show(const std::vector<uint16_t> &frame) {
        static FILE *trace = []() -> FILE * {
            const char *path = std::getenv("PAGER_PANEL_TRACE");
            if (!path)
                return nullptr;
            auto *out = std::fopen(path, "wb");
            assert(out);
            return out;
        }();
        if (trace) {
            const uint8_t full = force || frames == 0;
            assert(std::fwrite(&full, sizeof(full), 1, trace) == 1);
            assert(std::fwrite(frame.data(), sizeof(uint16_t), frame.size(), trace) == frame.size());
        }
        constexpr int w = TestPanel::width, h = TestPanel::height;
        int top = 0, end = h;
        if (!force) {
            const auto same = [&](int y) { return !memcmp(previous.data() + y * w, frame.data() + y * w, w * sizeof(uint16_t)); };
            while (top < end && same(top))
                ++top;
            while (end > top && same(end - 1))
                --end;
        }
        const size_t oldBytes = (end - top) * w * sizeof(uint16_t);
        const size_t before = panel.bytes;
        assert(graphics::PagerFamilyDisplay::present(panel, frame.data(), previous.data(), w, h, force));
        assert(panel.pixels == frame && !panel.swap);
        previous = frame;
        assert(panel.bytes - before <= oldBytes);
        assert((panel.clip == std::array<int32_t, 4>{0, 0, w, h}));
        stripBytes += oldBytes;
        ++frames;
        force = false;
    }
};

inline void checkDisplayEdges() {
    using graphics::PagerFamilyDisplay::present;
    DisplayReplay replay;
    auto frame = replay.previous;
    replay.show(frame);
    replay.show(frame);
    assert(replay.panel.writes == 1);
    frame.front() = frame.back() = 5;
    replay.show(frame);
    assert(replay.panel.writes == 3 && replay.panel.bytes == frame.size() * 2 + 4);
    // A stock overlay or display wake invalidates the panel even if the source is identical.
    replay.panel.pixels[17] = 73;
    replay.force = true;
    replay.show(frame);
    // Keep the caller's clip and byte order, then redraw when the full window returns.
    constexpr int w = TestPanel::width, h = TestPanel::height;
    replay.panel.clip = {15, 0, 10, 1};
    replay.panel.swap = true;
    frame[0] = frame[16] = 22;
    assert(!present(replay.panel, frame.data(), replay.previous.data(), w, h, false));
    assert(replay.panel.pixels[0] != 22 && replay.panel.pixels[16] == 22 && replay.panel.swap);
    assert((replay.panel.clip == std::array<int32_t, 4>{15, 0, 10, 1}));
    replay.panel.setClipRect(0, 0, w, h);
    assert(present(replay.panel, frame.data(), nullptr, w, h, true));
    assert(replay.panel.pixels == frame && replay.panel.swap);
}
