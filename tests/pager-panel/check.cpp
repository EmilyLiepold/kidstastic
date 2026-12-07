#include "dma-bus.h"
#include "graphics/PagerFamilyDisplayDiff.h"
#include "graphics/PagerMonoDisplay.h"
#include "graphics/TFTDisplay.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

constexpr int width = 480, height = 222, extent = width * height;
constexpr uint16_t TFT_MESH = 0xb64c, TFT_BLACK = 0;
constexpr uint8_t DISPLAYON = 0xaf, DISPLAYOFF = 0xae;
constexpr uint32_t wireWord(uint16_t value)
{
    return __builtin_bswap16(value);
}

namespace concurrency
{
static bool locked;
struct LockGuard {
    explicit LockGuard(int)
    {
        assert(!locked);
        locked = true;
    }
    ~LockGuard()
    {
        assert(locked);
        locked = false;
    }
};
} // namespace concurrency
constexpr int spiLock = 0;
namespace graphics::NotificationRenderer
{
static bool banner;
bool isOverlayBannerShowing()
{
    return banner;
}
} // namespace graphics::NotificationRenderer

static int attempts, failAfter = -1;
void *ps_malloc(size_t bytes)
{
    if (attempts++ == failAfter)
        return nullptr;
    auto *ptr = std::malloc(bytes);
    assert(ptr);
    std::memset(ptr, 0x5a, bytes);
    return ptr;
}

struct Panel : PagerTestBus<Panel> {
    std::vector<uint16_t> words = std::vector<uint16_t>(extent);
    std::array<int, 4> clip{0, 0, width, height};
    uint64_t windows = 0, bytes = 0, conversions = 0;
    int left = 0, nextRow = 0, endRow = 0, cols = 0;
    bool writing = false, swap = false;
    void wakeup() {}
    void powerSaveOff() {}
    void sleep() {}
    void powerSaveOn() {}
    void setBrightness(int) {}
    void getClipRect(int32_t *x, int32_t *y, int32_t *w, int32_t *h) const
    {
        *x = clip[0];
        *y = clip[1];
        *w = clip[2];
        *h = clip[3];
    }
    void startWrite()
    {
        assert(concurrency::locked && !writing);
        writing = true;
    }
    void setAddrWindow(int x, int y, int w, int h)
    {
        assert(writing && w > 0 && h > 0 && x >= clip[0] && y >= clip[1]);
        assert(x + w <= clip[0] + clip[2] && y + h <= clip[1] + clip[3]);
        left = x;
        nextRow = y;
        endRow = y + h;
        cols = w;
        ++windows;
    }
    void acceptWords(const uint16_t *src, int count)
    {
        assert(writing && count % cols == 0 && nextRow + count / cols <= endRow);
        if (count <= 32 && count % 2) {
            // The ESP32 SPI driver loads short writes into 32-bit registers.
            volatile uint8_t last = reinterpret_cast<const uint8_t *>(src)[2 * count + 1];
            (void)last;
        }
        for (int i = 0; i < count; i += cols)
            std::copy_n(src + i, cols, words.begin() + nextRow++ * width + left);
        bytes += count * 2;
    }
    void endWrite()
    {
        finishTransfer();
        assert(writing && nextRow == endRow);
        writing = false;
    }
#ifdef PAGER_PANEL_REFERENCE
    void setClipRect(int x, int y, int w, int h) { clip = {x, y, w, h}; }
    bool getSwapBytes() const { return swap; }
    void setSwapBytes(bool value) { swap = value; }
    void pushImage(int x, int y, int stride, int h, const uint16_t *src)
    {
        assert(concurrency::locked && swap);
        const int x0 = std::max(x, clip[0]), x1 = std::min(x + stride, clip[0] + clip[2]);
        const int y0 = std::max(y, clip[1]), y1 = std::min(y + h, clip[1] + clip[3]);
        if (x0 >= x1 || y0 >= y1)
            return;
        ++windows;
        for (int row = y0; row < y1; ++row)
            for (int col = x0; col < x1; ++col)
                words[row * width + col] = wireWord(src[(row - y) * stride + col - x]);
        conversions += (y1 - y0) * (x1 - x0);
        bytes += (y1 - y0) * (x1 - x0) * 2;
    }
#endif
} panel;
static Panel *tft = &panel;
static GpioPin light;
GpioPin *TFTDisplay::backlightEnable = &light;
TFTDisplay::TFTDisplay(uint8_t, int, int, OLEDDISPLAY_GEOMETRY, HW_I2C)
{
    linePixelBuffer = static_cast<uint16_t *>(std::calloc(width, sizeof(uint16_t)));
    assert(linePixelBuffer);
}
bool TFTDisplay::connect()
{
    return true;
}
void TFTDisplay::flipScreenVertically() {}
#include "driver.inc"

struct Pager : TFTDisplay {
    Pager() : TFTDisplay(0, 0, 0, 0, 0) {}
    using TFTDisplay::sendCommand;
#ifdef PAGER_PANEL_REFERENCE
    std::vector<uint16_t> renderer = std::vector<uint16_t>(extent);
#endif
    const uint16_t *paint(const std::vector<uint16_t> &cpu)
    {
#ifdef PAGER_PANEL_REFERENCE
        renderer = cpu;
        setFamilyFrame(renderer.data());
        return renderer.data();
#else
        auto *out = familyDrawBuffer();
        if (out) {
            std::transform(cpu.begin(), cpu.end(), out, wireWord);
            finishFamilyFrame();
        }
        return out;
#endif
    }
};
static void assertScreen(const std::vector<uint16_t> &cpu)
{
    assert(std::equal(cpu.begin(), cpu.end(), panel.words.begin(), [](uint16_t a, uint16_t b) { return wireWord(a) == b; }));
}

int main(int argc, char **)
{
    Pager pager;
    std::vector<uint16_t> frame(extent, 0xf800);
    const auto *first = pager.paint(frame);
    assert(first);
    pager.display();
    assertScreen(frame);
    auto windows = panel.windows;
    const auto *second = pager.paint(frame);
    assert(second);
#ifndef PAGER_PANEL_REFERENCE
    assert(first != second);
#endif
    pager.display();
    assert(panel.windows == windows);
    assert(pager.paint(frame) == first);
    pager.display();
    frame.back() = 0x001f;
    pager.paint(frame);
    pager.display();
    assertScreen(frame);
    // A partial draw must not make a mixed panel the next reference.
    panel.clip = {18, 3, 9, 17};
    frame.assign(extent, 0x07e0);
    pager.paint(frame);
    pager.display();
    assert(panel.words[3 * width + 18] == wireWord(0x07e0) && panel.words[0] == wireWord(0xf800));
    panel.clip = {0, 0, 0, 0};
    pager.paint(frame);
    pager.display();
    panel.clip = {0, 0, width, height};
    pager.paint(frame);
    pager.display();
    assertScreen(frame);
    // Interrupt a prepared color frame with a stock notification, then restore.
    graphics::NotificationRenderer::banner = true;
    pager.frame[0] = 1;
    pager.paint(frame);
    pager.display();
    assert(panel.words[0] == wireWord(TFT_MESH) && panel.words[1] == 0);
    graphics::NotificationRenderer::banner = false;
    pager.paint(frame);
    pager.display();
    assertScreen(frame);
    pager.sendCommand(DISPLAYOFF);
    std::fill(panel.words.begin(), panel.words.end(), 0xfedc);
    pager.sendCommand(DISPLAYON);
    pager.paint(frame);
    pager.display();
    assertScreen(frame);
#ifndef PAGER_PANEL_REFERENCE
    // An odd-width clip at the bottom right spans several DMA chunks. Exercise
    // either rotating slot failing with and without a prior in-flight transfer.
    panel.clip = {389, height - 21, 91, 21};
    for (int request : {1, 2, 3, 0}) {
        const int waits = panel.waits;
        panel.rejectSlots = request == 0;
        panel.failRequest = panel.requests + request;
        for (int i = 0; i < extent; ++i)
            frame[i] = static_cast<uint16_t>(i * 43 + request);
        pager.paint(frame);
        pager.display();
        assert(panel.waits == waits + 1 && !panel.pending);
        for (int y = height - 21; y < height; ++y)
            for (int x = 389; x < width; ++x)
                assert(panel.words[y * width + x] == wireWord(frame[y * width + x]));
    }
    panel.clip = {0, 0, width, height};
    panel.failRequest = -1;
    panel.rejectSlots = false;
    pager.paint(frame);
    pager.display();
    assertScreen(frame);
    // First-buffer failure keeps the monochrome fallback usable without repeated allocations.
    {
        Pager small;
        failAfter = attempts;
        assert(!small.paint(frame) && !small.paint(frame) && attempts == failAfter + 1);
        small.display();
        assert(panel.words[0] == 0);
    }
    // One usable buffer still paints every frame, including identical source content.
    {
        Pager small;
        failAfter = attempts + 1;
        const auto *single = small.paint(frame);
        small.display();
        assertScreen(frame);
        windows = panel.windows;
        assert(small.paint(frame) == single);
        small.display();
        assertScreen(frame);
        assert(panel.windows > windows);
    }
    failAfter = -1;
#endif
    if (argc > 1) {
        static_cast<PagerTestBus<Panel> &>(panel) = {};
        panel.bytes = panel.windows = panel.conversions = 0;
        int force;
        uint32_t frames = 0;
        while ((force = std::getc(stdin)) != EOF) {
            assert(std::fread(frame.data(), sizeof(uint16_t), extent, stdin) == extent);
            if (force)
                pager.sendCommand(DISPLAYON);
            pager.paint(frame);
            pager.display();
            assertScreen(frame);
            ++frames;
        }
        std::printf("%u frames, %llu bytes, %llu windows, %llu panel-side RGB565 conversions\n", frames,
                    (unsigned long long)panel.bytes, (unsigned long long)panel.windows, (unsigned long long)panel.conversions);
#ifndef PAGER_PANEL_REFERENCE
        std::printf("%d write submissions, %d DMA staging allocations, %zu final staging bytes\n", panel.submissions,
                    panel.allocations, (panel.slots[0].size() + panel.slots[1].size()) * sizeof(uint16_t));
#endif
    }
    std::puts("Native Pager presenter passed page alternation, clip recovery, overlays, wake and RGB565 channel order.");
}
