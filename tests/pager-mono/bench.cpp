#include "graphics/PagerMonoDisplay.h"
#include "panel.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

struct BenchPanel : Panel {
    void fillScreen(uint16_t c) {
        std::fill(pixels.begin(), pixels.end(), c); ++windows; words += W * H;
    }
    void pushRect(int x, int y, int w, int h, uint16_t *p) {
        startWrite(); setAddrWindow(x, y, w, h); writePixels(p, w, false); endWrite();
    }
};

struct Display {
    Frame buffer{}, buffer_back{};
    std::array<uint16_t, W> linePixelBuffer{};
    BenchPanel panel;
    static constexpr unsigned displayWidth = W, displayHeight = H, displayBufferSize = W * pages;
    void original(bool fromBlank) {
        auto *tft = &panel;
        constexpr uint16_t TFT_MESH = __builtin_bswap16(ink), TFT_BLACK = paper;
        uint8_t *buffer = this->buffer.data(), *buffer_back = this->buffer_back.data();
#include "original.inc"
    }
    void candidate(bool force) {
        graphics::PagerMonoDisplay::present(panel, buffer.data(), buffer_back.data(), W, H, linePixelBuffer.data(), ink, paper, force);
    }
};

using Update = void (Display::*)(bool);
enum class Work { overlay, cursor, idle };
struct Result { double us; unsigned windows, bytes; };
Result measure(const Frame &overlay, Update update, Work work) {
    Display d;
    d.buffer = overlay;
    (d.*update)(true);
    const int n = work == Work::overlay ? 50 : 1400;
    std::array<double, 7> times{};
    for (double &us : times) {
        d.panel.windows = d.panel.words = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) {
            if (work == Work::cursor)
                d.buffer[W * 11 + 23] ^= 0xff;
            (d.*update)(work == Work::overlay);
        }
        us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / n;
        d.panel.verify(d.buffer);
    }
    std::sort(times.begin(), times.end());
    return {times[times.size()/2], d.panel.windows / static_cast<unsigned>(n), 2 * d.panel.words / static_cast<unsigned>(n)};
}

int main(int argc, char **argv) {
    assert(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    std::string magic; int w, h, maxval;
    input >> magic >> w >> h >> maxval;
    assert(magic == "P6" && w == W && h == H && maxval == 255 && input.get() == '\n');
    Frame overlay{};
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            uint8_t rgb[3];
            input.read(reinterpret_cast<char *>(rgb), 3);
            assert(input && rgb[0] == rgb[1] && rgb[0] == rgb[2]);
            if (rgb[0])
                overlay[y / 8 * W + x] |= 1U << (y % 8);
        }
    for (auto work : {Work::overlay, Work::cursor, Work::idle}) {
        auto old = measure(overlay, &Display::original, work), now = measure(overlay, &Display::candidate, work);
        std::printf("%s windows %u -> %u, pixel bytes %u -> %u, host us/frame %.2f -> %.2f\n",
            work == Work::overlay ? "Opening stock overlay" : work == Work::cursor ? "Eight-pixel cursor" : "Unchanged stock frame",
            old.windows, now.windows, old.bytes, now.bytes, old.us, now.us);
    }
}
