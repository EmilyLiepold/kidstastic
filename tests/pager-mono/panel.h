#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

constexpr int W = 480, H = 222, pages = (H + 7) / 8;
constexpr uint16_t ink = 0x93ad, paper = 0;
using Frame = std::array<uint8_t, W * pages>;

struct Panel {
    std::vector<uint16_t> pixels = std::vector<uint16_t>(W * H, 0x4136);
    int cx = 0, cy = 0, cw = W, ch = H;
    int wx = 0, wy = 0, ww = 0, wh = 0, pos = 0;
    unsigned windows = 0, words = 0;
    bool writing = false;

    void getClipRect(int32_t *x, int32_t *y, int32_t *w, int32_t *h) const
    {
        *x = cx;
        *y = cy;
        *w = cw;
        *h = ch;
    }
    void startWrite()
    {
        assert(!writing);
        writing = true;
    }
    void setAddrWindow(int x, int y, int w, int h)
    {
        assert(writing && w > 0 && h > 0 && x >= cx && y >= cy && x + w <= cx + cw && y + h <= cy + ch);
        assert(x >= 0 && x + w <= W && y >= 0 && y + h <= H);
        wx = x;
        wy = y;
        ww = w;
        wh = h;
        pos = 0;
        ++windows;
    }
    void writePixels(const uint16_t *data, int n, bool swap)
    {
        assert(writing && !swap && pos + n <= ww * wh && pos % ww == 0 && n == ww);
        std::copy_n(data, n, pixels.begin() + (wy + pos / ww) * W + wx);
        pos += n;
        words += n;
    }
    void endWrite()
    {
        assert(writing && pos == ww * wh);
        writing = false;
    }

    void verify(const Frame &frame) const
    {
        for (int y = cy; y < std::min(H, cy + ch); ++y)
            for (int x = cx; x < std::min(W, cx + cw); ++x)
                assert(pixels[y * W + x] == ((frame[y / 8 * W + x] & (1 << (y % 8))) ? ink : paper));
    }
};
