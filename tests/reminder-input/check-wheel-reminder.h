graphics::PagerFamilyAlerts::Mode graphics::PagerFamilyAlerts::getMode() { return Mode::Vibrate; }

namespace wheelReminder
{
struct Keyboard { void capturePendingPagerKeys() {} };
Keyboard *cardKbI2cImpl = nullptr;
constexpr int32_t i2sPlaybackPollMs = 10;
struct Audio { bool isPlaying() const { return false; } void stop() {} };
Audio *audioThread = nullptr;

class ExternalNotificationModule
{
  public:
    graphics::PagerFamilyReminder::Episode familyReminder;
    bool familySoundPlaying = false;
    uint32_t familySoundGeneration = 0;
    unsigned repeats = 0;
    graphics::PagerFamilyReminder::Context familyReminderContext() const
    {
        return {17, graphics::PagerFamilyReminder::inputGeneration(), true, rotaryEncoderImpl->settledPendingPress()};
    }
    void playFamilyAlert(uint32_t) { ++repeats; }
    int32_t runOnce();
};
#include "wheel-reminder.inc"
} // namespace wheelReminder

void checkWheelReminder(RotaryEncoderImpl &wheel)
{
    rotaryEncoderImpl = &wheel;
    enum class Case { Queued, Completed, Held, TinyPulse, Bounce, OldQueued, OldHeld, OldRelease, NewAfterOld, Wake, Radio };
    for (auto input : {Case::Queued, Case::Completed, Case::Held, Case::TinyPulse, Case::Bounce, Case::OldQueued,
                       Case::OldHeld, Case::OldRelease, Case::NewAfterOld, Case::Wake, Case::Radio}) {
        buttonEdge(HIGH, timeMs + 300);
        sample(wheel, timeMs);
        broker.processInputEventQueue();
        const bool old = input == Case::OldQueued || input == Case::OldHeld || input == Case::OldRelease ||
                         input == Case::NewAfterOld || input == Case::Bounce;
        if (old) {
            buttonEdge(LOW, timeMs + 300);
            if (input == Case::OldQueued || input == Case::Bounce)
                sample(wheel, timeMs + 25);
            else
                timeMs += 25; // The contact is already settled at message arrival.
        }
        const auto start = timeMs + 300;
        timeMs = start;
        wheelReminder::ExternalNotificationModule module;
        assert(module.familyReminder.accept(start, module.familyReminderContext(), 123, 45, false));
        const auto visible = injected;
        const auto due = start + 120000;
        if (input == Case::Wake || input == Case::Radio) {
            notifyLightSleep.notifyObservers(nullptr);
            digitalWrite(wheelPress, LOW);
            timeMs = due - 1;
            notifyLightSleepEnd.notifyObservers(input == Case::Wake ? ESP_SLEEP_WAKEUP_GPIO : ESP_SLEEP_WAKEUP_EXT1);
        } else if (input == Case::Bounce || input == Case::OldRelease || input == Case::NewAfterOld) {
            buttonEdge(HIGH, due - 140);
            sample(wheel, timeMs);
            if (input != Case::OldRelease) {
                buttonEdge(LOW, input == Case::Bounce ? timeMs + 2 : timeMs + 70);
                sample(wheel, timeMs);
                buttonEdge(HIGH, timeMs + (input == Case::Bounce ? 2 : 35));
            }
        } else if (!old) {
            buttonEdge(LOW, due - 45);
            if (input != Case::Held)
                buttonEdge(HIGH, timeMs + (input == Case::TinyPulse ? 2 : 35));
            if (input == Case::Queued)
                sample(wheel, timeMs);
        }
        // Notify before broker dispatch and, for raw inputs, before the FreeRTOS poll worker.
        timeMs = due;
        const auto queued = eventQueue.size();
        const auto wait = module.runOnce();
        const bool repeat = input == Case::TinyPulse || input == Case::Bounce || input == Case::OldQueued ||
                            input == Case::OldHeld || input == Case::OldRelease || input == Case::Radio;
        if (module.repeats != repeat || injected != visible || eventQueue.size() != queued)
            std::cerr << "wheel reminder case " << int(input) << ": repeat=" << module.repeats
                      << ", expected=" << repeat << ", pending=" << wheel.settledPendingPress() << "\n";
        assert(module.repeats == repeat && injected == visible && eventQueue.size() == queued);
        assert(wait == (repeat ? 120000 : 250));
        assert(module.runOnce() == wait && module.repeats == repeat);
        sample(wheel, due + 1);
    }
    std::cout << "Wheel deadline, queue-before-dispatch, held-before-arrival, settled pending, bounce and sleep ordering passed\n";
}
