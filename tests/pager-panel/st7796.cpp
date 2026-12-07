// Compile the pinned graphics library on its host port. Only GPIO, elapsed time
// and the SPI device below the ST7796 are simulated.
#include "graphics/PagerFamilyDisplayDiff.h"
#include "graphics/PagerMonoDisplay.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <lgfx/v1/Bus.hpp>
#include <lgfx/v1/LGFXBase.hpp>
#include <lgfx/v1/panel/Panel_ST7796.hpp>
#include <lgfx/v1/platforms/common.hpp>
#include <vector>

namespace lgfx
{
inline namespace v1
{
void gpio_hi(uint32_t) {}
void gpio_lo(uint32_t) {}
bool gpio_in(uint32_t)
{
    return false;
}
void pinMode(int_fast16_t, pin_mode_t) {}
void delay(unsigned long) {}
void delayMicroseconds(unsigned int) {}
unsigned long millis()
{
    return 0;
}
} // namespace v1
} // namespace lgfx

constexpr int width = 480, height = 222, count = width * height;
constexpr int rowOffset = 49;
class PanelBus : public lgfx::Bus_NULL
{
  public:
    uint8_t *getDMABuffer(uint32_t length) override { return staging.getBuffer(length); }

    bool writeCommand(uint32_t value, uint_fast8_t bits) override
    {
        assert(bits == 8);
        command = value;
        if (command == 0x2c) { // RAMWR starts at the last CASET/PASET origin.
            x = firstX;
            y = firstY;
            ++windows;
        }
        return true;
    }

    void writeData(uint32_t value, uint_fast8_t bits) override
    {
        if (command == 0x2a || command == 0x2b) {
            assert(bits == 32);
            const int first = __builtin_bswap16(static_cast<uint16_t>(value));
            const int last = __builtin_bswap16(static_cast<uint16_t>(value >> 16));
            if (command == 0x2a) {
                firstX = first;
                lastX = last;
            } else {
                firstY = first;
                lastY = last;
            }
        }
    }

    void writePixels(lgfx::pixelcopy_t *converter, uint32_t length) override
    {
        // The reference uses LovyanGFX's color converter.
        std::vector<uint16_t> converted(length);
        assert(converter->dst_bits == 16);
        converter->fp_copy(converted.data(), 0, length, converter);
        writeBytes(reinterpret_cast<uint8_t *>(converted.data()), 2 * length, true, false);
    }

    void writeBytes(const uint8_t *data, uint32_t length, bool dc, bool) override
    {
        assert(command == 0x2c && dc && length % 2 == 0);
        bytes += length;
        for (unsigned i = 0; i < length; i += 2) {
            assert(x >= 0 && x < width && x <= lastX && y >= rowOffset && y < rowOffset + height && y <= lastY);
            glass[(y - rowOffset) * width + x] = (uint16_t(data[i]) << 8) | data[i + 1];
            if (++x > lastX) {
                x = firstX;
                ++y;
            }
        }
    }

    std::vector<uint16_t> glass = std::vector<uint16_t>(count);
    uint64_t bytes = 0;
    unsigned windows = 0;

  private:
    lgfx::FlipBuffer staging;
    uint32_t command = 0;
    int x = 0, y = 0, firstX = 0, lastX = 0, firstY = 0, lastY = 0;
};

int main(int argc, char **)
{
    PanelBus bus;
    lgfx::Panel_ST7796 device;
    lgfx::LGFX_Device display;
    auto config = device.config();
    config.panel_width = config.memory_width = height;
    config.panel_height = config.memory_height = width;
    config.offset_x = rowOffset;
    config.offset_y = 0;
    config.offset_rotation = 3;
    device.config(config);
    device.setBus(&bus);
    display.setPanel(&device);
    display.setRotation(0);
    display.setColorDepth(16);
    assert(display.width() == width && display.height() == height);

    std::vector<uint16_t> cpu(count);
    std::vector<uint16_t> previous(count + 1), next = previous;
    unsigned frames = 0;
    for (;;) {
        bool force = frames == 0;
        if (argc > 1) {
            const int tag = std::getc(stdin);
            if (tag == EOF)
                break;
            force = tag != 0;
            assert(std::fread(cpu.data(), sizeof(uint16_t), count, stdin) == count);
        } else if (!frames) {
            for (unsigned i = 0; i < count; ++i)
                cpu[i] = static_cast<uint16_t>((i * 79u) ^ (i / 17));
        } else if (frames < 185) {
            for (unsigned n = 0; n <= frames % 9; ++n)
                cpu[(frames * 151u + n * 1583u) % count] ^= 0x938d;
        } else
            break;
#ifdef PAGER_PANEL_REFERENCE
        std::copy(cpu.begin(), cpu.end(), next.begin());
#else
        std::transform(cpu.begin(), cpu.end(), next.begin(), [](uint16_t word) { return __builtin_bswap16(word); });
#endif
        assert(graphics::PagerFamilyDisplay::present(display, next.data(), previous.data(), width, height, force));
        assert(cpu == bus.glass);
        previous.swap(next);
        ++frames;
    }
    assert(frames);
    std::printf("%u RGB565 frames through pinned LovyanGFX and ST7796, %u windows, %llu bytes, exact pixels and offsets\n",
                frames, bus.windows, static_cast<unsigned long long>(bus.bytes));

    std::array<uint8_t, width *((height + 7) / 8)> mono{}, shadow{};
    std::array<uint16_t, width> row{};
    constexpr uint16_t ink = 0xe63b;
    for (unsigned i = 0; i < mono.size(); ++i)
        mono[i] = static_cast<uint8_t>(133u * i + i / 29);
    assert(graphics::PagerMonoDisplay::present(display, mono.data(), shadow.data(), width, height, row.data(),
                                               __builtin_bswap16(ink), 0, true));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            assert(bus.glass[y * width + x] == ((mono[y / 8 * width + x] & (1u << (y % 8))) ? ink : 0));
}
