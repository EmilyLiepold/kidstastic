#include "graphics/PagerMonoDisplay.h"
#include "panel.h"
#include <cstdio>
#include <random>

int main()
{
    Frame frame{}, old{};
    std::array<uint16_t, W> line{};
    Panel panel;
    bool refresh = true;
    auto draw = [&]() {
        panel.windows = panel.words = 0;
        refresh = !graphics::PagerMonoDisplay::present(panel, frame.data(), old.data(), W, H, line.data(), ink, paper, refresh);
        panel.verify(frame);
        if (!refresh)
            assert(old == frame);
    };
    // Previously a blank forced redraw retained the lit pixels in the shadow.
    old.fill(0xff);
    draw();
    assert(panel.windows == 1 && panel.words == W * H);
    frame[W - 1] = 1;
    draw();
    assert(panel.windows == 1 && panel.words == 1);
    draw();
    assert(!panel.windows && !panel.words);
    frame[W / 2] = 0xff;
    draw();
    assert(panel.windows == 1 && panel.words == 8);
    frame.back() = 0xc0; // Padding below the last six visible rows.
    draw();
    assert(!panel.windows && !panel.words);
    frame.back() |= 0x20;
    draw();
    assert(panel.windows == 1 && panel.words == 1);

    panel.cx = 21;
    panel.cy = 14;
    panel.cw = 76;
    panel.ch = 23;
    auto before = panel.pixels;
    frame.fill(0xff);
    draw();
    assert(refresh && panel.windows == 1 && panel.words == 76 * 23);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (x < 21 || x >= 97 || y < 14 || y >= 37)
                assert(before[y * W + x] == panel.pixels[y * W + x]);
    panel.cw = 0;
    draw();
    assert(refresh && !panel.windows && !panel.words);
    panel.cx = panel.cy = 0;
    panel.cw = W;
    panel.ch = H;
    draw();
    assert(!refresh && panel.windows == 1 && panel.words == W * H);

    std::mt19937 rng(819);
    for (int i = 0; i < 240; ++i) {
        if (i % 13 == 2) {
            for (auto &v : frame)
                v = static_cast<uint8_t>(rng());
        } else if (i % 5) {
            const unsigned changes = rng() % 60 + 1;
            for (unsigned n = 0; n < changes; ++n)
                frame[rng() % frame.size()] ^= 1U << (rng() % 8);
        }
        refresh = i % 33 == 12;
        draw();
    }
    std::puts("Monochrome display passed forced clears, exact sparse writes, clips, padding and 240 mixed frames.");
}
