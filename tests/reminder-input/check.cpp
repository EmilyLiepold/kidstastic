#include "input/InputBroker.h"
#include "input/PagerSelectPress.h"
#include "input/RotaryEncoderImpl.h"
#include "sleep.h"
#include <Fsm.h>
#ifdef PAGER_FAMILY_UI
#include "graphics/PagerFamilyAlerts.h"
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
unsigned dispatchWakeups = 0;
unsigned resumeWakeups = 0;
size_t dispatchCursor = 0;
bool queueAvailable = true;
} // namespace

InputBroker *inputBroker = &broker;

uint32_t millis() { return timeMs; }
int digitalRead(uint8_t pin) { return pins.at(pin); }
void digitalWrite(uint8_t pin, int value) { pins.at(pin) = value; }
void attachInterrupt(uint8_t pin, void (*handler)(), int) { interruptHandlers.at(pin) = handler; }
void detachInterrupt(uint8_t pin) { interruptHandlers.at(pin) = nullptr; }
#ifdef PAGER_FAMILY_UI
namespace graphics::PagerFamilyReminder {
void recordLocalInput();
void recordWheelPress(uint32_t);
void onLocalInput() { ++signals; recordLocalInput(); }
void onWheelPress(uint32_t pressId) { ++signals; recordWheelPress(pressId); }
}
#endif

InputBroker::InputBroker() = default;
struct Display {
    bool awake = true;
    bool isScreenOn() const { return awake; }
} display;
Display *screen = &display;
constexpr int EVENT_INPUT = 1;
constexpr int EVENT_WAKE_TIMER = 2;
constexpr int fixtureSleep = 3;
void on() { display.awake = true; }
void dark() { display.awake = false; }
State stateON(on, nullptr, nullptr, "ON");
State stateLS(dark, nullptr, nullptr, "LS");
State stateNB(dark, nullptr, nullptr, "NB");
State stateDARK(dark, nullptr, nullptr, "DARK");
Fsm powerFSM(&stateON);
void initPowerStates()
{
    constexpr bool isRouter = false;
#include "wake-transitions.inc"
    powerFSM.add_transition(&stateON, &stateLS, fixtureSleep, nullptr, "sleep");
    powerFSM.add_transition(&stateDARK, &stateLS, fixtureSleep, nullptr, "sleep");
    powerFSM.run_machine();
}
struct Notification { bool nagging() const { return false; } void stopNow() {} };
Notification *externalNotificationModule = nullptr;

class VisibleInput : public Observer<const InputEvent *>
{
    int onNotify(const InputEvent *) override { ++injected; return 0; }
};
void InputBroker::requestPollSoon(InputPollable *) { ++polls; }

constexpr int pdTRUE = 1;
constexpr uint32_t portMAX_DELAY = UINT32_MAX;
int xPortInIsrContext() { return 0; } // RotaryEncoderImpl::pollOnce runs in the input worker.
int xQueueSendFromISR(QueueHandle_t, const InputEvent *, void *) { std::abort(); }
int xQueueReceive(QueueHandle_t, InputEvent *event, int)
{
    if (dispatchCursor == eventQueue.size())
        return 0;
    *event = eventQueue[dispatchCursor++];
    return pdTRUE;
}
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
        if (dispatchWakeups < eventQueue.size())
            ++dispatchWakeups;
        else
            ++resumeWakeups;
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

#ifdef PAGER_FAMILY_UI
#include "check-wheel-reminder.h"
#endif

int main()
{
    initPowerStates();
    VisibleInput visible;
    visible.observe(&broker);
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

    buttonEdge(1, 800);
    sample(wheel, 800);
    display.awake = false;
    buttonEdge(0, 1100);
    sample(wheel, 1100);
    const InputEvent wake = eventQueue.back();
    assert(wake.inputEvent == INPUT_BROKER_SELECT && wake.physicalPressId);
    const auto beforeWake = injected;
    broker.injectInputEvent(&wake);
    assert(injected == beforeWake);
    display.awake = true;
    const auto beforeHold = eventQueue.size();
    sample(wheel, 1350);
#ifdef PAGER_FAMILY_UI
    assert(eventQueue.size() == beforeHold);
#else
    assert(eventQueue.size() == beforeHold + 1 && eventQueue.back().physicalPressId == wake.physicalPressId);
    broker.injectInputEvent(&eventQueue.back());
    assert(injected == beforeWake);
#endif
    buttonEdge(1, 1450);
    sample(wheel, 1450);
    buttonEdge(0, 1600);
    sample(wheel, 1600);
    assert(eventQueue.back().physicalPressId && eventQueue.back().physicalPressId != wake.physicalPressId);
    broker.injectInputEvent(&eventQueue.back());
    assert(injected == beforeWake + 1);

    // These earlier checks manually dispatched selected records. Start the light-sleep trace with an empty RTOS queue.
    dispatchCursor = eventQueue.size();
    for (const auto cause : {ESP_SLEEP_WAKEUP_GPIO, ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_EXT1, ESP_SLEEP_WAKEUP_GPIO}) {
        const bool quickTap = cause == ESP_SLEEP_WAKEUP_GPIO && resumeWakeups != 0;
        const bool expectedWake = cause == ESP_SLEEP_WAKEUP_GPIO && !quickTap;
        const auto beforeResume = resumeWakeups;
        const auto beforeSignal = signals;
        const auto beforeInput = injected;
        buttonEdge(HIGH, timeMs + 300);
        sample(wheel, timeMs);
        powerFSM.trigger(fixtureSleep);
        assert(powerFSM.getState() == &stateLS);
        notifyLightSleep.notifyObservers(nullptr);
        assert(!interruptHandlers[wheelPress]);
        digitalWrite(wheelPress, LOW);
        if (quickTap)
            digitalWrite(wheelPress, HIGH); // Cannot attribute a released press to a GPIO wake reason.
        notifyLightSleepEnd.notifyObservers(cause);
        assert(powerFSM.getState() == &stateLS && resumeWakeups == beforeResume + expectedWake);
        assert(signals == beforeSignal + expectedWake * localSignal);
        powerFSM.trigger(EVENT_WAKE_TIMER); // lsIdle returns to DARK before main.cpp drains the broker.
        assert(powerFSM.getState() == &stateDARK);
        broker.processInputEventQueue();
        assert(powerFSM.getState() == (expectedWake ? &stateON : &stateDARK));
        assert(injected == beforeInput);
        if (quickTap)
            continue;
        const auto queued = eventQueue.size();
        for (unsigned step : {1, 0, 2, 3}) {
            digitalWrite(wheelA, step & 1);
            digitalWrite(wheelB, step >> 1);
            sample(wheel, timeMs + 250);
        }
        assert(eventQueue.size() == queued && signals == beforeSignal + expectedWake * localSignal);
        // Sampling the same held switch again after another light sleep cannot wake or claim another interaction.
        powerFSM.trigger(fixtureSleep);
        notifyLightSleep.notifyObservers(nullptr);
        notifyLightSleepEnd.notifyObservers(ESP_SLEEP_WAKEUP_GPIO);
        powerFSM.trigger(EVENT_WAKE_TIMER);
        broker.processInputEventQueue();
        assert(powerFSM.getState() == &stateDARK && resumeWakeups == beforeResume + expectedWake);
        assert(injected == beforeInput && signals == beforeSignal + expectedWake * localSignal);
        powerFSM.trigger(EVENT_INPUT); // Display lit by another source for the fresh-press check.
        buttonEdge(HIGH, timeMs + 300);
        sample(wheel, timeMs);
        buttonEdge(LOW, timeMs + 3); // Release bounce of the wake contact must never become a button repeat.
        sample(wheel, timeMs);
        buttonEdge(HIGH, timeMs + 3);
        sample(wheel, timeMs);
        assert(eventQueue.size() == queued && signals == beforeSignal + expectedWake * localSignal);
        buttonEdge(LOW, timeMs + 300);
        sample(wheel, timeMs);
        broker.processInputEventQueue();
        assert(injected == beforeInput + 1 && eventQueue.size() == queued + 1);
        assert(eventQueue.back().inputEvent == INPUT_BROKER_SELECT && eventQueue.back().physicalPressId);
    }

    powerFSM.trigger(EVENT_INPUT);
    const auto beforeComplete = eventQueue.size();
    const auto beforeCompleteSignals = signals;
    const auto beforeCompleteVisible = injected;
    buttonEdge(LOW, timeMs + 400);
    buttonEdge(HIGH, timeMs + 2);
    sample(wheel, timeMs + 50);
    assert(eventQueue.size() == beforeComplete && signals == beforeCompleteSignals); // Electrical pulse.
    buttonEdge(LOW, timeMs + 400);
    const auto pressed = PagerSelectPress::latest(); // Same captured generation as the UI's intervening paint.
    buttonEdge(HIGH, timeMs + 35);
    buttonEdge(LOW, timeMs + 3); // Bounce never acquires a post-paint identity.
    buttonEdge(HIGH, timeMs + 2);
    sample(wheel, timeMs + 80); // Both physical edges arrived before the worker ran.
    broker.processInputEventQueue();
    assert(eventQueue.size() == beforeComplete + 1 && injected == beforeCompleteVisible + 1);
    assert(signals == beforeCompleteSignals + localSignal && eventQueue.back().physicalPressId == pressed);
    assert(!PagerSelectPress::isAfter(eventQueue.back().physicalPressId, pressed));
    sample(wheel, timeMs + 500);
    assert(eventQueue.size() == beforeComplete + 1);

#ifdef PAGER_FAMILY_UI
    checkWheelReminder(wheel);
#endif
    queueAvailable = false;
    broker.queueInputEvent(&external);
    assert(dispatchWakeups == eventQueue.size());
    std::cout << "Pager hardware wheel edges, deferred dispatch, and synthetic input checks passed\n";
}
