#include "input/InputBroker.h"
#include "input/RotaryEncoderImpl.h"
#include "sleep.h"
#ifdef PAGER_FAMILY_UI
#include "graphics/PagerFamilyReminder.h"
#include "input/PagerSelectPress.h"
#endif

#include <array>
#include <cassert>
#include <iostream>
#include <vector>

namespace
{
constexpr uint8_t wheelA = 40;
constexpr uint8_t wheelB = 41;
constexpr uint8_t wheelPress = 7;
#ifdef PAGER_FAMILY_UI
constexpr unsigned localSignal = 1;
#else
constexpr unsigned localSignal = 0;
#endif

uint32_t timeMs = 0;
unsigned signals = 0;
unsigned polls = 0;
unsigned injected = 0;
std::array<int, 49> pins{};
std::array<void (*)(), 49> interruptHandlers{};
std::vector<InputEvent> eventQueue;
unsigned signalsAtQueue = 0;
InputBroker broker;
unsigned dispatchWakeups = 0;
bool queueAvailable = true;
} // namespace

InputBroker *inputBroker = &broker;

uint32_t millis() { return timeMs; }
int digitalRead(uint8_t pin) { return pins.at(pin); }
void digitalWrite(uint8_t pin, int value) { pins.at(pin) = value; }
void attachInterrupt(uint8_t pin, void (*handler)(), int) { interruptHandlers.at(pin) = handler; }
void detachInterrupt(uint8_t pin) { interruptHandlers.at(pin) = nullptr; }
#ifdef PAGER_FAMILY_UI
void graphics::PagerFamilyReminder::onLocalInput() { ++signals; }
#endif

InputBroker::InputBroker() = default;
int InputBroker::handleInputEvent(const InputEvent *)
{
    ++injected;
    return 0;
}
void InputBroker::requestPollSoon(InputPollable *) { ++polls; }

constexpr int pdTRUE = 1;
constexpr uint32_t portMAX_DELAY = UINT32_MAX;
int xPortInIsrContext() { return 0; } // RotaryEncoderImpl::pollOnce runs in the input worker.
int xQueueSendFromISR(QueueHandle_t, const InputEvent *, void *) { std::abort(); }
int xQueueSend(QueueHandle_t, const InputEvent *event, uint32_t timeout)
{
    assert(timeout == portMAX_DELAY);
    if (!queueAvailable)
        return 0;
    eventQueue.push_back(*event);
    signalsAtQueue = signals;
    return pdTRUE;
}

namespace concurrency
{
struct {
    void interrupt()
    {
        // The event must be available to the main loop by the time it wakes.
        assert(dispatchWakeups < eventQueue.size());
        ++dispatchWakeups;
    }
} mainDelay;
}
#include "queue-event.inc"

void sample(RotaryEncoderImpl &wheel, uint32_t at)
{
    timeMs = at;
    wheel.pollOnce();
}

void buttonEdge(int level, uint32_t at)
{
    timeMs = at;
    digitalWrite(wheelPress, level);
    assert(interruptHandlers[wheelPress]);
    interruptHandlers[wheelPress]();
}

void turn(RotaryEncoderImpl &wheel, const std::array<unsigned, 4> &states, uint32_t start, input_broker_event expected)
{
    const auto before = signals;
    const auto queued = eventQueue.size();
    for (size_t step = 0; step < states.size(); ++step) {
        digitalWrite(wheelA, states[step] & 1);
        digitalWrite(wheelB, states[step] >> 1);
        sample(wheel, start + step);
        if (step < states.size() - 1)
            assert(signals == before && eventQueue.size() == queued);
    }
    assert(signals == before + localSignal && eventQueue.size() == queued + 1);
    assert(eventQueue.back().inputEvent == expected && signalsAtQueue == signals);
}

int main()
{
    RotaryEncoderImpl wheel;
    assert(wheel.init() && interruptHandlers[wheelPress]);
    buttonEdge(0, 995);
    assert(polls == 1 && signals == 0 && eventQueue.empty());
#ifdef PAGER_FAMILY_UI
    const auto pressedBeforePaint = PagerSelectPress::latest();
    assert(pressedBeforePaint != 0 && eventQueue.empty());
#endif
    sample(wheel, 1000);
    assert(signals == localSignal && eventQueue.size() == 1);
    assert(eventQueue.back().inputEvent == INPUT_BROKER_SELECT && signalsAtQueue == signals);
#ifdef PAGER_FAMILY_UI
    assert(eventQueue.back().physicalPressId == pressedBeforePaint);
#endif

    buttonEdge(1, 1003);
    sample(wheel, 1003);
    buttonEdge(0, 1006);
    sample(wheel, 1006);
    sample(wheel, 1300);
    assert(signals == localSignal);
#ifdef PAGER_FAMILY_UI
    assert(eventQueue.size() == 1);
#endif

    notifyLightSleep.notifyObservers(nullptr);
    assert(!interruptHandlers[wheelPress]);
    notifyLightSleepEnd.notifyObservers(ESP_SLEEP_WAKEUP_TIMER);
    assert(interruptHandlers[wheelPress] && signals == localSignal);
    sample(wheel, 1330);
    assert(signals == localSignal);

    buttonEdge(1, 1380);
    sample(wheel, 1380);
    buttonEdge(0, 1550);
    sample(wheel, 1550);
    assert(signals == 2 * localSignal);
#ifdef PAGER_FAMILY_UI
    assert(eventQueue.size() == 2 && PagerSelectPress::isAfter(eventQueue.back().physicalPressId, pressedBeforePaint));
#endif
    buttonEdge(1, 1590);
    sample(wheel, 1590);

    turn(wheel, {1, 0, 2, 3}, 1700, INPUT_BROKER_USER_PRESS);
    turn(wheel, {2, 0, 1, 3}, 1800, INPUT_BROKER_ALT_PRESS);
    const InputEvent external{"RotaryEncoder", INPUT_BROKER_SELECT, 0, 0, 0};
    broker.injectInputEvent(&external);
    broker.queueInputEvent(&external);
    assert(injected == 1 && signals == 4 * localSignal);

    buttonEdge(0, UINT32_MAX - 30);
    sample(wheel, UINT32_MAX - 30);
    assert(signals == 5 * localSignal);
    const size_t beforeWrap = eventQueue.size();
    sample(wheel, UINT32_MAX - 20); // Still down, 10 ms after the last accepted press.
    assert(eventQueue.size() == beforeWrap);
    buttonEdge(1, UINT32_MAX - 10);
    sample(wheel, UINT32_MAX - 10);
    buttonEdge(0, 10);
    sample(wheel, 10);
    assert(signals == 5 * localSignal);
    sample(wheel, 169); // 200 ms since UINT32_MAX - 30.
    assert(eventQueue.size() == beforeWrap);
    sample(wheel, 170);
#ifdef PAGER_FAMILY_UI
    assert(eventQueue.size() == beforeWrap); // Select needs a new physical edge.
#else
    assert(eventQueue.size() == beforeWrap + 1 && eventQueue.back().inputEvent == INPUT_BROKER_SELECT);
#endif

    assert(dispatchWakeups == eventQueue.size());
    std::cout << eventQueue.size() << " queued events; " << dispatchWakeups << " main-loop wake signals\n";
    queueAvailable = false;
    broker.queueInputEvent(&external);
    assert(dispatchWakeups == eventQueue.size());
    std::cout << "Pager hardware wheel edges, deferred dispatch, and synthetic input checks passed\n";
}
