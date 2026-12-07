#include "input/InputBroker.h"
#include "input/RotaryEncoderImpl.h"
#include "sleep.h"
#ifdef PAGER_FAMILY_UI
#include "graphics/PagerFamilyReminder.h"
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
void InputBroker::queueInputEvent(const InputEvent *event)
{
    eventQueue.push_back(*event);
    signalsAtQueue = signals;
}

void sample(RotaryEncoderImpl &wheel, uint32_t at)
{
    timeMs = at;
    wheel.pollOnce();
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
    interruptHandlers[wheelPress]();
    assert(polls == 1 && signals == 0);
    sample(wheel, 0);
    assert(signals == 0 && eventQueue.empty());

    digitalWrite(wheelPress, 0);
    sample(wheel, 1000);
    assert(signals == localSignal && eventQueue.size() == 1);
    assert(eventQueue.back().inputEvent == INPUT_BROKER_SELECT && signalsAtQueue == signals);

    digitalWrite(wheelPress, 1);
    sample(wheel, 1003);
    digitalWrite(wheelPress, 0);
    sample(wheel, 1006);
    sample(wheel, 1300);
    assert(signals == localSignal);

    notifyLightSleep.notifyObservers(nullptr);
    assert(!interruptHandlers[wheelPress]);
    notifyLightSleepEnd.notifyObservers(ESP_SLEEP_WAKEUP_TIMER);
    assert(interruptHandlers[wheelPress] && signals == localSignal);
    sample(wheel, 1330);
    assert(signals == localSignal);

    digitalWrite(wheelPress, 1);
    sample(wheel, 1380);
    digitalWrite(wheelPress, 0);
    sample(wheel, 1550);
    assert(signals == 2 * localSignal);
    digitalWrite(wheelPress, 1);
    sample(wheel, 1590);

    turn(wheel, {1, 0, 2, 3}, 1700, INPUT_BROKER_USER_PRESS);
    turn(wheel, {2, 0, 1, 3}, 1800, INPUT_BROKER_ALT_PRESS);
    const InputEvent external{"RotaryEncoder", INPUT_BROKER_SELECT, 0, 0, 0};
    broker.injectInputEvent(&external);
    broker.queueInputEvent(&external);
    assert(injected == 1 && signals == 4 * localSignal);

    digitalWrite(wheelPress, 0);
    sample(wheel, UINT32_MAX - 30);
    assert(signals == 5 * localSignal);
    digitalWrite(wheelPress, 1);
    sample(wheel, UINT32_MAX - 10);
    digitalWrite(wheelPress, 0);
    sample(wheel, 10);
    assert(signals == 5 * localSignal);

    std::cout << "Pager hardware wheel edges, deferred dispatch, and synthetic input checks passed\n";
}
