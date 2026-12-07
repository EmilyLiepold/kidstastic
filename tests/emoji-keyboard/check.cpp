#include "configuration.h"
#include "detect/ScanI2C.h"
#include "graphics/PagerFamilyUI.h"
#ifdef PAGER_FAMILY_UI
#include "graphics/PagerFamilyAlerts.h"
#include "graphics/PagerFamilyReminder.h"
#include "input/PagerSelectPress.h"
#endif
#include "input/kbI2cBase.h"
#ifndef PAGER_FAMILY_UI
#include "input/TLoraPagerKeyboard.h"
#endif
#include "main.h"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <vector>
#include <ThreadController.h>

TwoWire Wire;
TwoWire Wire1;
ScanI2C::DeviceAddress cardkb_found{ScanI2C::WIRE, TCA8418_KB_ADDR};
uint8_t kb_model = 0x84;

uint32_t nowMs = 0;
uint32_t composeScope = 0;
uint32_t backlight = 0;
int keyboardIntLevel = HIGH;
void (*keyIsr)(void *) = nullptr;
void *keyIsrContext = nullptr;
bool keyWakeLevel = false;
bool dropAwakeEdge = false;
uint8_t keyAtAttachment = 0;
void attachInterruptArg(uint8_t pin, void (*handler)(void *), void *context, int mode)
{
    assert(pin == KB_INT && mode == FALLING && !keyWakeLevel && !keyIsr);
    keyIsr = handler;
    keyIsrContext = context;
    if (keyAtAttachment) {
        // Worst-case timing: the physical event is already latched, so the new handler receives no falling edge.
        Wire.fifo.push_back(keyAtAttachment);
        Wire.keyLatched = true;
        keyAtAttachment = 0;
    }
}
void detachInterrupt(uint8_t pin)
{
    assert(pin == KB_INT && keyIsr);
    keyIsr = nullptr;
    keyIsrContext = nullptr;
}
void keyFallingEdge()
{
    if (keyIsr && !dropAwakeEdge)
        keyIsr(keyIsrContext);
}

struct Display {
    bool awake = true;
    bool isScreenOn() const { return awake; }
} display;
Display *screen = &display;
constexpr int EVENT_INPUT = 1;
struct {
    unsigned triggers = 0;
    void trigger(int event) { assert(event == EVENT_INPUT); ++triggers; }
} powerFSM;
struct Notification {
    bool active = false;
    void (*onStop)() = nullptr;
    bool nagging() const { return active; }
    void stopNow()
    {
        active = false;
        if (onStop)
            onStop();
    }
} notification;
Notification *externalNotificationModule = &notification;
struct {
    struct { bool enabled = true; } external_notification;
} moduleConfig;
InputBroker::InputBroker() = default;
#include "broker.inc"

uint32_t millis() { return nowMs; }
int digitalRead(uint8_t pin)
{
    assert(pin == KB_INT);
    return (Wire.configRegister & 1) && Wire.keyLatched ? LOW : keyboardIntLevel;
}
void ledcWrite(uint8_t, uint32_t brightness) { backlight = brightness; }
uint32_t graphics::PagerFamilyUI::emojiComposeScope() { return composeScope; }

ScanI2C::DeviceAddress::DeviceAddress(I2CPort port, uint8_t address) : port(port), address(address) {}
BBQ10Keyboard::BBQ10Keyboard() = default;
void BBQ10Keyboard::begin(uint8_t, TwoWire *) {}
void BBQ10Keyboard::setBacklight(float) {}
uint8_t BBQ10Keyboard::keyCount() const { return 0; }
BBQ10Keyboard::KeyEvent BBQ10Keyboard::keyEvent() const { return {}; }
MPR121Keyboard::MPR121Keyboard() = default;
void MPR121Keyboard::begin(uint8_t, TwoWire *) {}
void MPR121Keyboard::trigger() {}
bool MPR121Keyboard::hasEvent() { return false; }
char MPR121Keyboard::dequeueEvent() { return 0; }

class Keyboard : public KbI2cBase
{
  public:
    Keyboard() : KbI2cBase("cardKB") {}
    using KbI2cBase::runOnce;
};

class Events : public Observer<const InputEvent *>
{
  public:
    void expect(input_broker_event event, uint8_t key)
    {
        assert(received.size() == 1);
        assert(received[0].inputEvent == event && received[0].kbchar == key);
        assert(std::strcmp(received[0].source, "cardKB") == 0);
        received.clear();
    }

    std::vector<InputEvent> received;
    std::vector<uint8_t> arriveOnNotify;

  private:
    int onNotify(const InputEvent *event) override
    {
        received.push_back(*event);
        Wire.fifo.insert(Wire.fifo.end(), arriveOnNotify.begin(), arriveOnNotify.end());
        arriveOnNotify.clear();
        return 0;
    }
};

constexpr uint8_t space = 31;
constexpr uint8_t symbol = 21;
constexpr uint8_t enter = 20;
constexpr uint8_t a = 11;
constexpr uint8_t backspace = 30;

constexpr uint8_t down(uint8_t key) { return key | 0x80; }

static Keyboard keyboard;

// The broker unregisters from its sources on destruction. Its keyboard source must outlive it.
InputBroker broker;
InputBroker *inputBroker = &broker;

int32_t poll(uint32_t time, std::initializer_list<uint8_t> raw = {})
{
    nowMs = time;
    Wire.fifo.insert(Wire.fifo.end(), raw.begin(), raw.end());
    return keyboard.runOnce();
}

void checkRegularKeys(Events &events)
{
    assert(poll(0) == 300);
    poll(100, {down(space)});
    assert(events.received.empty());
    poll(160, {space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');

    poll(300, {down(space)});
    assert(poll(1000) == 300 && events.received.empty());
    poll(1010, {space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');

    poll(1030, {down(a)});
    poll(1060, {a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    poll(1100, {down(enter)});
    poll(1130, {enter});
    events.expect(INPUT_BROKER_SELECT, 0);
    poll(1150, {down(backspace)});
    poll(1180, {backspace});
    events.expect(INPUT_BROKER_BACK, 0x08);
}

void checkSymbolBacklight(Events &events)
{
    poll(1200, {down(symbol)});
    poll(1230, {symbol});
    poll(1300, {down(space)});
    poll(1920);
    assert(events.received.empty() && backlight == 0);
    poll(1950, {space});
    assert(events.received.empty() && backlight == 40);
    poll(2050, {down(symbol)});
    poll(2080, {symbol});
}

#ifdef PAGER_FAMILY_UI
void checkFamilyHold(Events &events)
{
    assert(poll(2100) == 30);
    poll(2300, {down(space)});
    poll(2360, {space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');
    poll(2500, {down(space), space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');

    poll(2600, {down(space)});
    poll(3199);
    poll(3200);
    poll(3220, {down(space)});
    assert(events.received.empty());
    poll(3240, {space, space});
    events.expect(INPUT_BROKER_ANYKEY, INPUT_BROKER_MSG_EMOTE_LIST);

    poll(3300, {down(space)});
    poll(3700, {a});
    poll(3950);
    poll(4100, {space});
    assert(events.received.empty());

    poll(4190, {down(space)});
    poll(4800);
    composeScope = 0;
    assert(poll(4810) == 300);
    composeScope = 2;
    poll(4820, {space});
    assert(events.received.empty());

    poll(5000, {down(space), down(a), space, a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(Wire.fifo.empty());
}

void checkInterruptedFifo(Events &events)
{
    poll(5200, {down(space)});
    poll(5850);
    poll(5900, {97, 97, 97, 97, 97, space, 97, 97, 97, 97});
    assert(events.received.empty() && Wire.fifo.empty());

    poll(6000, {down(space)});
    poll(6650);
    Wire.failEventRead = true;
    poll(6700, {space, down(a), a});
    assert(events.received.empty() && Wire.fifo.size() == 3);
    poll(6730);
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(Wire.fifo.empty());

    poll(6920, {down(space), space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');

    poll(6930, {down(space)});
    poll(7530);
    Wire.failCountRead = true;
    poll(7560);
    poll(7590, {space});
    assert(events.received.empty()); // A failed sample cannot qualify a held gesture.
}

void checkHoldAtPollBoundary(Events &events)
{
    poll(7000, {down(space)});
    poll(7599);
    // The controller gives no timestamp for the actual release between these polls.
    poll(7600, {space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');

    poll(7700, {down(space)});
    poll(8300);
    poll(8330, {space});
    events.expect(INPUT_BROKER_ANYKEY, INPUT_BROKER_MSG_EMOTE_LIST);
}

void checkReminderInput(Events &events)
{
    const unsigned before = graphics::PagerFamilyReminder::inputGeneration();
    poll(8500, {down(a)});
    assert(graphics::PagerFamilyReminder::inputGeneration() == before + 1 && events.received.empty());
    poll(8530, {down(a)});
    poll(8550, {a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    poll(8580, {a, 97, down(97)});
    assert(graphics::PagerFamilyReminder::inputGeneration() == before + 1 && events.received.empty());

    const InputEvent injected{"cardKB", INPUT_BROKER_ANYKEY, 'a', 0, 0};
    keyboard.notifyObservers(&injected);
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(graphics::PagerFamilyReminder::inputGeneration() == before + 1);

    poll(8630, {down(a), a, down(space), space});
    assert(graphics::PagerFamilyReminder::inputGeneration() == before + 3 && events.received.size() == 2);
    assert(events.received[0].kbchar == 'a' && events.received[1].kbchar == ' ');
    events.received.clear();

    poll(8660, {down(a), a, 97, 97, 97, 97, 97, 97, 97, 97});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(graphics::PagerFamilyReminder::inputGeneration() == before + 3);
}

void checkSelectPressIdentity(Events &events)
{
    const auto wheelOpenedReview = PagerSelectPress::issue();
    nowMs = 8800;
    Wire.fifo.push_back(down(enter));
    Wire.failCountRead = true;
    assert(!keyboard.capturePendingPagerKeys() && PagerSelectPress::latest() == wheelOpenedReview);
    Wire.failEventRead = true;
    assert(!keyboard.capturePendingPagerKeys() && PagerSelectPress::latest() == wheelOpenedReview);
    assert(keyboard.capturePendingPagerKeys() && events.received.empty());
    const auto fence = PagerSelectPress::latest();
    assert(PagerSelectPress::isAfter(fence, wheelOpenedReview));
    poll(8830, {down(enter), enter, enter});
    assert(events.received.size() == 1 && events.received[0].physicalPressId == fence);
    events.expect(INPUT_BROKER_SELECT, 0);

    poll(8900, {down(enter), enter, down(a), a});
    assert(events.received.size() == 2 && events.received[0].inputEvent == INPUT_BROKER_SELECT);
    assert(PagerSelectPress::isAfter(events.received[0].physicalPressId, fence));
    assert(events.received[1].kbchar == 'a' && events.received[1].physicalPressId == 0);
    events.received.clear();
}

void checkNestedCaptureBacklog(Events &events)
{
    class Capture : public Observer<const InputEvent *>
    {
      public:
        std::vector<uint32_t> ids;
        unsigned capturesLeft = 0;

        void pair()
        {
            Wire.fifo = {down(a), a, down(enter), enter};
            const auto before = PagerSelectPress::latest();
            assert(keyboard.capturePendingPagerKeys() && Wire.fifo.empty());
            const auto id = PagerSelectPress::latest();
            assert(PagerSelectPress::isAfter(id, before));
            ids.push_back(id);
        }

      private:
        int onNotify(const InputEvent *) override
        {
            if (capturesLeft) {
                --capturesLeft;
                pair(); // The frame-presented callback can capture more FIFO records during dispatch.
            }
            return 0;
        }
    } capture;
    capture.observe(&keyboard);
    for (unsigned i = 0; i < 512; ++i)
        capture.pair();
    assert(events.received.empty());
    capture.capturesLeft = 512;
    poll(nowMs + 30);
    assert(capture.capturesLeft == 0 && capture.ids.size() == 1024 && events.received.size() == 2048);
    for (size_t i = 0; i < capture.ids.size(); ++i) {
        const auto &letter = events.received[2 * i];
        const auto &select = events.received[2 * i + 1];
        assert(letter.kbchar == 'a' && letter.physicalPressId == 0);
        assert(select.inputEvent == INPUT_BROKER_SELECT && select.physicalPressId == capture.ids[i]);
    }
    events.received.clear();
    poll(nowMs + 30);
    assert(events.received.empty());
}

void checkTimerWrap(Events &events)
{
    poll(0x7fffff00, {down(a)});
    poll(0x7fffff30, {a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    poll(0xfffffe00, {down(space)});
    poll(115);
    assert(events.received.empty());
    poll(175, {space});
    events.expect(INPUT_BROKER_ANYKEY, INPUT_BROKER_MSG_EMOTE_LIST);
}
#endif

void checkKeyboardBus(Events &events)
{
    composeScope = 1;
#ifdef PAGER_FAMILY_UI
    constexpr int32_t pollMs = 30;
#else
    constexpr int32_t pollMs = 300;
#endif
    const auto start = Wire.countReads;
    const auto clears = Wire.irqClears;
    for (unsigned i = 0; i < 100; ++i)
        assert(poll(nowMs + pollMs) == pollMs);
    const unsigned idleCountReads = Wire.countReads - start;
    const unsigned idleClears = Wire.irqClears - clears;
    assert(idleCountReads == 100 && idleClears == 0);

    // A deasserted or disconnected interrupt must never hide real FIFO events.
    const auto beforeBurst = Wire.countReads;
    constexpr uint8_t q = 1;
    poll(nowMs + pollMs, {down(a), a, down(space), space, down(q), q});
    assert(events.received.size() == 3 && events.received[0].kbchar == 'a' && events.received[1].kbchar == ' ' &&
           events.received[2].kbchar == 'q' && Wire.fifo.empty());
    events.received.clear();
    const unsigned burstCountReads = Wire.countReads - beforeBurst;
    assert(burstCountReads == 2);

    // A key arriving while a batch is being dispatched should be delivered in the same pass, in FIFO order.
    events.arriveOnNotify = {down(space), space};
    poll(nowMs + pollMs, {down(a), a, down(a), a});
    assert(events.received.size() == 3 && events.received[0].kbchar == 'a' && events.received[1].kbchar == 'a' &&
           events.received[2].kbchar == ' ');
    events.received.clear();

    keyboardIntLevel = LOW;
    poll(nowMs + pollMs);
    assert(Wire.irqClears == clears + 1 && events.received.empty());
    keyboardIntLevel = HIGH;
    poll(nowMs + pollMs, {down(q)});
    Wire.failEventRead = true;
    poll(nowMs + pollMs, {q});
    assert(events.received.empty() && Wire.fifo.size() == 1);
    poll(nowMs + pollMs);
    events.expect(INPUT_BROKER_ANYKEY, 'q');

    constexpr uint8_t shift = 29;
    poll(nowMs + pollMs, {down(shift), shift});
    poll(nowMs + 1500, {down(a), a});
    events.expect(INPUT_BROKER_ANYKEY, 'A');
    poll(nowMs + pollMs, {down(shift), shift});
    poll(nowMs + 1501, {down(a), a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');

    std::cout << "100 idle compose polls: " << idleCountReads << " count reads, " << idleClears
              << " interrupt clears; three-key burst: " << burstCountReads << " count reads\n";
}

void checkMatchedReleases(Events &events)
{
    constexpr uint8_t q = 1, shift = 29;
    poll(nowMs + 30, {down(a), down(q), a, q});
    assert(events.received.size() == 2 && events.received[0].kbchar == 'a' && events.received[1].kbchar == 'q');
    events.received.clear();
    poll(nowMs + 30, {down(a), down(q), q, a});
    assert(events.received.size() == 2 && events.received[0].kbchar == 'q' && events.received[1].kbchar == 'a');
    events.received.clear();

    poll(nowMs + 30, {down(enter), a, q, backspace}); // An unrelated release cannot select or send.
    assert(events.received.empty());
    poll(nowMs + 30, {down(enter), enter, enter});
    events.expect(INPUT_BROKER_SELECT, 0);

    poll(nowMs + 30, {down(shift), down(shift), down(a), down(q), shift, a, q});
    assert(events.received.size() == 2 && events.received[0].kbchar == 'A' && events.received[1].kbchar == 'q');
    events.received.clear();
}

void checkFullFifoRecovery(Events &events)
{
    constexpr uint8_t shift = 29;
    const auto start = Wire.statusReads;
    for (bool loseRelease : {false, true}) {
        poll(nowMs + 30, {down(shift), down(a), a}); // A consumes the modifier, Shift remains physically held.
        events.expect(INPUT_BROKER_ANYKEY, 'A');
        Wire.overflow = loseRelease;
        poll(nowMs + 30, {down(a), a, down(a), a, down(a), a, down(a), a, down(a), a});
        assert(events.received.size() == 5 && !Wire.overflow);
        for (const auto &event : events.received)
            assert(event.kbchar == 'a');
        events.received.clear();
        if (loseRelease) {
            // Shift-up was lost after the FIFO filled. A genuinely new Shift+A must work.
            poll(nowMs + 30, {down(shift), shift, down(a), a});
            events.expect(INPUT_BROKER_ANYKEY, 'A');
        } else {
            // Still the original held Shift. Repeated down records cannot re-latch it.
            poll(nowMs + 30, {down(shift), shift, down(a), a});
            events.expect(INPUT_BROKER_ANYKEY, 'a');
        }
    }
    assert(Wire.statusReads - start == 2);
    for (bool failStatus : {false, true}) {
        poll(nowMs + 30, {down(enter)});
        Wire.overflow = !failStatus;
        Wire.failStatusRead = failStatus;
        poll(nowMs + 30, {97, 97, 97, 97, 97, 97, 97, 97, 97, 97});
        poll(nowMs + 30, {down(enter), enter}); // A repeated down cannot revive an uncertain Select.
        assert(events.received.empty());
        poll(nowMs + 30, {down(enter), enter});
        events.expect(INPUT_BROKER_SELECT, 0);
    }
}

void checkWakeBoundary(Events &raw)
{
    Events actions;
    broker.registerSource(&keyboard);
    actions.observe(&broker);
    config.device.buzzer_mode = meshtastic_Config_DeviceConfig_BuzzerMode_SYSTEM_ONLY;
    for (const uint8_t key : {a, enter, uint8_t{29}, space}) {
        display.awake = false;
        notification.active = true;
        const auto before = powerFSM.triggers;
        const auto haptics = drv.starts;
        poll(nowMs + 30, {down(key)});
        assert(powerFSM.triggers == before + 1 && drv.starts == haptics + 1 && !notification.active && actions.received.empty());
        display.awake = true; // Normal screen wake is asynchronous.
        poll(nowMs + 700, {down(key), key, key});
        assert(actions.received.empty() && raw.received.empty() && drv.starts == haptics + 1);
    }
    poll(nowMs + 30, {down(a), a});
    actions.expect(INPUT_BROKER_ANYKEY, 'a');
    raw.expect(INPUT_BROKER_ANYKEY, 'a');
    poll(nowMs + 30, {down(enter), enter});
    actions.expect(INPUT_BROKER_SELECT, 0);
    raw.expect(INPUT_BROKER_SELECT, 0);

    // A wheel detent wakes through the same broker. A subsequent, visible detent navigates.
    const InputEvent turn{"RotaryEncoder", INPUT_BROKER_DOWN, 0, 0, 0};
    display.awake = false;
    broker.injectInputEvent(&turn);
    assert(actions.received.empty());
    display.awake = true;
    broker.injectInputEvent(&turn);
    assert(actions.received.size() == 1 && actions.received.front().inputEvent == INPUT_BROKER_DOWN);
    config.device.buzzer_mode = 0;
}

#ifndef PAGER_FAMILY_UI
void checkCallbackTransport()
{
    static std::deque<uint8_t> fifo;
    TLoraPagerKeyboard callbackKeyboard;
    const auto read = [](uint8_t, uint8_t reg, uint8_t *value, uint8_t) -> uint8_t {
        *value = 0;
        if (reg == 0x03)
            *value = fifo.size();
        else if (reg == 0x04 && !fifo.empty()) {
            *value = fifo.front();
            fifo.pop_front();
        }
        return 0;
    };
    callbackKeyboard.begin(read, nullptr, TCA8418_KB_ADDR);
    fifo = {down(a), a};
    callbackKeyboard.trigger();
    assert(callbackKeyboard.hasEvent() && callbackKeyboard.dequeueEvent() == 'a' && !callbackKeyboard.hasEvent());
}
#endif

#include "check-key-sleep.h"
#include "check-key-interrupt.h"
#ifdef PAGER_FAMILY_UI
#include "check-reminder-order.h"
#endif

int main()
{
    Events events;
    events.observe(&keyboard);
    checkRegularKeys(events);
    composeScope = 1;
    checkSymbolBacklight(events);
#ifdef PAGER_FAMILY_UI
    checkFamilyHold(events);
    checkInterruptedFifo(events);
    checkHoldAtPollBoundary(events);
    checkReminderInput(events);
    checkSelectPressIdentity(events);
    checkNestedCaptureBacklog(events);
    checkTimerWrap(events);
    std::cout << "Pager raw Space hold, compose scope, rollover, FIFO, and keyboard broker replay passed\n";
#else
    poll(2200, {down(space)});
    assert(poll(2900) == 300 && events.received.empty());
    poll(2930, {space});
    events.expect(INPUT_BROKER_ANYKEY, ' ');
    std::cout << "Stock Pager Space and Symbol+Space replay passed\n";
#endif
    checkKeyboardBus(events);
    checkMatchedReleases(events);
    checkFullFifoRecovery(events);
    checkWakeBoundary(events);
    checkLightSleepKey(events);
    checkAwakeKeyInterrupt(events);
#ifdef PAGER_FAMILY_UI
    checkReminderWakeOrder(events);
#endif
#ifndef PAGER_FAMILY_UI
    checkCallbackTransport();
#endif
    poll(nowMs + UINT32_C(0x80000001), {down(a), a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
}
