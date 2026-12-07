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
using FrameCallback = void (*)();
enum FrameFocus { FOCUS_PRESERVE, FOCUS_MODULE };
struct UIFrameEvent {
    enum Action { REGENERATE_FRAMESET, REGENERATE_FRAMESET_BACKGROUND, REDRAW_ONLY, SWITCH_TO_TEXTMESSAGE } action;
};
enum notificationTypeEnum { none, text_input };
enum StatusType { STATUS_TYPE_NODE, STATUS_TYPE_POWER };
namespace meshtastic {
struct Status {
    StatusType type;
    StatusType getStatusType() const { return type; }
};
}
struct NodeStatus {
    unsigned total = 2;
    unsigned getLastNumTotal() const { return 1; }
    unsigned getNumTotal() const { return total; }
} nodes, *nodeStatus = &nodes;
struct NodeDB {
    bool updateGUI = false;
} db, *nodeDB = &db;
struct PowerStatus {
    bool getHasUSB() const { return true; }
} power, *powerStatus = &power;


struct OLEDDisplayUiState {
    uint64_t lastUpdate = 0;
    unsigned ticksSinceLastStateSwitch = 0;
    FrameState frameState = FIXED;
    unsigned currentFrame = 0;
    bool isIndicatorDrawn = true;
};

class OLEDDisplayUi
{
  public:
    void setTargetFPS(uint8_t fps);
    void disableAllIndicators() {}
    void setFrames(FrameCallback *frameFunctions, uint8_t frameCount);
    void resetState();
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
    FrameCallback *frameFunctions = nullptr;
    uint8_t frameCount = 0;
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
static bool latestChat = false;
bool isLatestFamilyChatVisible() { return latestChat; }

bool handleInputEvent(const InputEvent &event) { return event.accepted; }

void onFramePresented(bool (*capture)())
{
    if (confirmationPainted && capture())
        ++confirmations;
    confirmationPainted = false;
}
} // namespace graphics::PagerFamilyUI

namespace PagerFamilyUI = graphics::PagerFamilyUI;

struct NotificationRenderer {
    static inline notificationTypeEnum current_notification_type = none;
    static bool isOverlayBannerShowing() { return covered; }
};

class Screen
{
  public:
    void runNow();
    void input(const InputEvent *event);
    uint32_t step();
    int handleStatusUpdate(const meshtastic::Status *arg);
    int handleUIFrameEvent(const UIFrameEvent *arg);
    unsigned regenerations = 0, forced = 0;
    bool screenOn = true, lastPowerUSBState = false;
    bool showingNormalScreen = true;
    OLEDDisplayUi display;
    unsigned schedulingRequests = 0, stockRequests = 0;

  private:
    bool isFamilyFrameActive() const { return showingNormalScreen && !error_code; }
    bool isFamilyFrameUncovered() const;
    void setFrameImmediateDraw(FrameCallback *drawFrames);
    void setFrames(FrameFocus) {
        if (NotificationRenderer::current_notification_type != text_input) {
            ++regenerations;
            static FrameCallback frame[] = {nullptr};
            setFrameImmediateDraw(frame);
        }
    }
    void forceDisplay(bool force) { assert(force); ++forced; }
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

static void checkBackgroundUpdates()
{
    Screen display;
    now = 2010;
    display.display.getUiState()->lastUpdate = now;
    const meshtastic::Status count{STATUS_TYPE_NODE}, usb{STATUS_TYPE_POWER};
    const UIFrameEvent background{UIFrameEvent::REGENERATE_FRAMESET_BACKGROUND}, focus{UIFrameEvent::REGENERATE_FRAMESET};
    const UIFrameEvent redraw{UIFrameEvent::REDRAW_ONLY}, text{UIFrameEvent::SWITCH_TO_TEXTMESSAGE};
    graphics::PagerFamilyUI::latestChat = false; // composing while the next input paint is pending
    const InputEvent key{true};
    display.input(&key);
    for (int i = 0; i < 12; ++i) {
        now += 3;
        db.updateGUI = true;
        display.handleStatusUpdate(&count);
        assert(!db.updateGUI);
        display.handleUIFrameEvent(&background);
        display.step();
    }
    std::cerr << "12 interleaved node-count and background-module pairs: " << display.regenerations
              << " frameset resets, " << display.display.frames << " paints before the pending input deadline\n";
    assert(display.regenerations == 0 && display.display.frames == 0 && display.schedulingRequests == 1);
    now = 2060;
    display.step();
    assert(display.display.frames == 1);

    // The painted chat has no displayed node count. A node discovery alone should not wake the display thread.
    graphics::PagerFamilyUI::latestChat = true;
    display.handleStatusUpdate(&count);
    display.handleUIFrameEvent(&background);
    assert(!display.regenerations && display.schedulingRequests == 1);
    // Find Family can resolve a just-added node's name. Keep one prompt paint with no clock reset.
    graphics::PagerFamilyUI::latestChat = false;
    display.handleStatusUpdate(&count);
    display.handleStatusUpdate(&count);
    assert(display.display.getUiState()->lastUpdate == 2060 && display.schedulingRequests == 2);
    now += 50;
    display.step();
    assert(display.display.frames == 2);

    display.handleUIFrameEvent(&redraw);
    assert(display.stockRequests == 1 && !display.regenerations);
    display.handleUIFrameEvent(&focus);
    display.handleUIFrameEvent(&text);
    assert(display.regenerations == 2);
    display.handleStatusUpdate(&usb);
    assert(display.forced == 1);
    NotificationRenderer::current_notification_type = text_input;
    display.handleStatusUpdate(&count);
    display.handleUIFrameEvent(&background);
    assert(display.regenerations == 2 && display.schedulingRequests == 2);
    NotificationRenderer::current_notification_type = none;
    covered = true;
    display.handleStatusUpdate(&count);
    display.handleUIFrameEvent(&background);
    covered = false;
    error_code = 1;
    display.handleUIFrameEvent(&background);
    error_code = 0;
    display.screenOn = false;
    display.handleStatusUpdate(&count);
    assert(display.regenerations == 6);
}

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

    checkBackgroundUpdates();
    std::cout << "Pager repaint coalesces at 50 ms with idle, overlay, wrap, and post-paint confirmation verified\n";
}
