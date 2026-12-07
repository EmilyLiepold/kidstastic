#include "configuration.h"
#include "detect/ScanI2C.h"
#include "graphics/PagerFamilyUI.h"
#ifdef PAGER_FAMILY_UI
#include "graphics/PagerFamilyReminder.h"
#include "input/PagerSelectPress.h"
#endif
#include "input/kbI2cBase.h"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <vector>

TwoWire Wire;
TwoWire Wire1;
ScanI2C::DeviceAddress cardkb_found{ScanI2C::WIRE, TCA8418_KB_ADDR};
uint8_t kb_model = 0x84;

uint32_t nowMs = 0;
uint32_t composeScope = 0;
uint32_t backlight = 0;
int keyboardIntLevel = HIGH;

uint32_t millis() { return nowMs; }
int digitalRead(uint8_t pin)
{
    assert(pin == KB_INT);
    return keyboardIntLevel;
}
void ledcWrite(uint8_t, uint32_t brightness) { backlight = brightness; }
uint32_t graphics::PagerFamilyUI::emojiComposeScope() { return composeScope; }
#ifdef PAGER_FAMILY_UI
unsigned localInputSignals = 0;
void graphics::PagerFamilyReminder::onLocalInput() { ++localInputSignals; }
#endif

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
    const unsigned before = localInputSignals;
    poll(8500, {down(a)});
    assert(localInputSignals == before + 1 && events.received.empty());
    poll(8530, {down(a)});
    poll(8550, {a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    poll(8580, {a, 97, down(97)});
    assert(localInputSignals == before + 1 && events.received.empty());

    const InputEvent injected{"cardKB", INPUT_BROKER_ANYKEY, 'a', 0, 0};
    keyboard.notifyObservers(&injected);
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(localInputSignals == before + 1);

    poll(8630, {down(a), a, down(space), space});
    assert(localInputSignals == before + 3 && events.received.size() == 2);
    assert(events.received[0].kbchar == 'a' && events.received[1].kbchar == ' ');
    events.received.clear();

    poll(8660, {down(a), a, 97, 97, 97, 97, 97, 97, 97, 97});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(localInputSignals == before + 3);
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
    poll(nowMs + UINT32_C(0x80000001), {down(a), a});
    events.expect(INPUT_BROKER_ANYKEY, 'a');
}
