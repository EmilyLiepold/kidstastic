#include "graphics/PagerFamilyFrameSchedule.h"
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>

using graphics::PagerFamilyFrameSchedule;

static uint32_t now;
static unsigned long millis() { return now; }
static bool covered, runASAP;
static uint32_t targetFramerate = 1;
static unsigned error_code;

enum FrameState { FIXED, IN_TRANSITION };

struct OLEDDisplayUiState {
    uint64_t lastUpdate = 0;
    unsigned ticksSinceLastStateSwitch = 0;
    FrameState frameState = FIXED;
};

class OLEDDisplayUi
{
  public:
    void setTargetFPS(uint8_t fps);
    int16_t update();
    OLEDDisplayUiState *getUiState() { return &state; }
    uint16_t updateInterval = 1000;
    unsigned frames = 0;
    std::function<void()> duringTick;

  private:
    void tick()
    {
        ++frames;
        if (duringTick)
            duringTick();
    }

    OLEDDisplayUiState state;
    bool autoTransition = false;
    uint16_t timePerFrame = 5000, timePerTransition = 500;
    uint16_t ticksPerFrame = 0, ticksPerTransition = 0;
};

struct InputEvent {
    bool accepted;
};

namespace graphics::PagerFamilyUI
{
static unsigned confirmations;
static bool confirmationPainted;

bool handleInputEvent(const InputEvent &event) { return event.accepted; }

void onFramePresented(bool (*capture)())
{
    if (confirmationPainted && capture())
        ++confirmations;
    confirmationPainted = false;
}
} // namespace graphics::PagerFamilyUI

struct NotificationRenderer {
    static bool isOverlayBannerShowing() { return covered; }
};

class Screen
{
  public:
    void runNow();
    void input(const InputEvent *event);
    uint32_t step();
    bool showingNormalScreen = true;
    OLEDDisplayUi display;
    unsigned schedulingRequests = 0, stockRequests = 0;

  private:
    bool isFamilyFrameActive() const { return showingNormalScreen && !error_code; }
    void requestFamilyInputFrame();
    void updateFamilyInputFrame(bool covered);
    void setInterval(unsigned interval)
    {
        assert(!interval);
        ++schedulingRequests;
    }
    void setFastFramerate() { ++stockRequests; }
    enum class Cmd { NOOP };
    struct ScreenCmd {
        Cmd cmd;
    };
    void enqueueCmd(ScreenCmd) {}

    OLEDDisplayUi *ui = &display;
    graphics::PagerFamilyFrameSchedule familyFrameSchedule;
};

#define ARDUINO 1
#include "refresh-methods.inc"

int main()
{
    const InputEvent key{true}, unrelated{false};
    Screen screen;
    now = 1000;
    assert(screen.step() == 1000 && screen.display.frames == 1);

    OLEDDisplayUi baseline;
    baseline.getUiState()->lastUpdate = now;
    now = 1001;
    baseline.setTargetFPS(5);
    baseline.update();
    baseline.setTargetFPS(1);
    assert(baseline.frames == 0);

    screen.input(&unrelated);
    assert(screen.schedulingRequests == 0);
    screen.input(&key);
    assert(runASAP && screen.schedulingRequests == 1);
    assert(screen.step() == 49 && screen.display.frames == 1);
    now = 1020;
    screen.input(&key);
    assert(screen.schedulingRequests == 1 && screen.step() == 30 && screen.display.frames == 1);
    assert(graphics::PagerFamilyUI::confirmations == 0);
    screen.display.duringTick = [&] {
        graphics::PagerFamilyUI::confirmationPainted = true;
        screen.runNow();
    };
    now = 1050;
    assert(screen.step() == 50 && screen.display.frames == 2 && screen.display.updateInterval == 1000);
    assert(screen.stockRequests == 0 && graphics::PagerFamilyUI::confirmations == 1);
    screen.display.duringTick = {};
    now = 1100;
    assert(screen.step() == 1000 && screen.display.frames == 3);
    now = 1999;
    baseline.update();
    assert(baseline.frames == 0 && screen.step() == 1000 && screen.display.frames == 3);

    now = 2000;
    baseline.update();
    assert(baseline.frames == 1);
    screen.input(&key);
    covered = true;
    assert(screen.step() == 1000 && screen.display.frames == 3);
    covered = false;
    screen.showingNormalScreen = false;
    screen.input(&key);
    assert(screen.schedulingRequests == 2);
    screen.runNow();
    assert(screen.stockRequests == 1);

    Screen wrap;
    now = UINT32_MAX - 25;
    wrap.display.getUiState()->lastUpdate = now;
    now = UINT32_MAX - 10;
    wrap.input(&key);
    assert(wrap.step() == 35 && wrap.display.frames == 0);
    now = 24;
    assert(wrap.step() == 1000 && wrap.display.frames == 1 && wrap.display.updateInterval == 1000);

    std::cout << "Pager repaint coalesces at 50 ms with idle, overlay, wrap, and post-paint confirmation verified\n";
}
