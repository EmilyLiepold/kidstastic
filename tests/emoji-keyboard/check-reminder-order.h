graphics::PagerFamilyAlerts::Mode graphics::PagerFamilyAlerts::getMode() { return Mode::Vibrate; }

namespace reminderOrder
{
Keyboard *cardKbI2cImpl = &keyboard;
struct Wheel { uint32_t settledPendingPress() const { return 0; } };
Wheel *rotaryEncoderImpl = nullptr;
constexpr int32_t i2sPlaybackPollMs = 10;
struct Audio {
    unsigned stops = 0;
    bool isPlaying() const { return true; }
    void stop() { ++stops; }
} audio, *audioThread = &audio;
struct { void stop() {} } drv;

class ExternalNotificationModule
{
  public:
    graphics::PagerFamilyReminder::Episode familyReminder;
    unsigned repeats = 0;
    bool familySoundPlaying = false;
    uint32_t familySoundGeneration = 17;
    graphics::PagerFamilyReminder::Context familyReminderContext() const
    {
        return {17, graphics::PagerFamilyReminder::inputGeneration(), true};
    }
    void setIntervalFromNow(int32_t) {}
    void playFamilyAlert(uint32_t) { ++repeats; }
    int32_t runOnce();
    void stopNow();
    void familyReminderSettingsChanged();
};
#include "reminder-order.inc"
ExternalNotificationModule *active;
} // namespace reminderOrder

void checkReminderWakeOrder(Events &raw)
{
    using reminderOrder::ExternalNotificationModule;
    enum class Input { Empty, ReadFailure, VisibleKey, WakeKey };
    for (auto input : {Input::Empty, Input::ReadFailure, Input::VisibleKey, Input::WakeKey}) {
        ExternalNotificationModule module;
        const bool hasKey = input == Input::VisibleKey || input == Input::WakeKey;
        const auto start = nowMs;
        const auto generation = graphics::PagerFamilyReminder::inputGeneration();
        assert(module.familyReminder.accept(start, module.familyReminderContext(), 123, 45, false));
        const auto countReads = Wire.countReads;
        assert(module.runOnce() == 120000 && Wire.countReads == countReads);

        nowMs = start + 119999;
        display.awake = input != Input::WakeKey;
        keySleep::keyInSleep = hasKey ? down(a) : 0;
        const auto cause = keySleep::doLightSleep(1, nullptr);
        assert(cause == (hasKey ? keySleep::ESP_SLEEP_WAKEUP_GPIO : keySleep::ESP_SLEEP_WAKEUP_TIMER));
        if (hasKey)
            Wire.key(a);
        keySleep::keyInSleep = 0;
        Wire.failCountRead = input == Input::ReadFailure;
        const auto stops = reminderOrder::audio.stops;
        if (input == Input::WakeKey) {
            // A dark-screen press can synchronously call stopNow via the broker while runOnce owns the reminder.
            reminderOrder::active = &module;
            module.familySoundPlaying = true;
            notification.active = true;
            notification.onStop = [] { reminderOrder::active->stopNow(); };
        }
        nowMs = start + 120000;
        // Match real task order. No keyboard poll happened between waking and this deadline.
        assert(module.runOnce() == (hasKey ? 250 : 120000));
        assert(module.repeats == (hasKey ? 0u : 1u));
        assert(graphics::PagerFamilyReminder::inputGeneration() == generation + hasKey);
        assert(raw.received.empty());
        assert(reminderOrder::audio.stops == stops + (input == Input::WakeKey));
        notification.onStop = nullptr;
        reminderOrder::active = nullptr;
        display.awake = true;
        poll(nowMs + 1);
        if (input == Input::VisibleKey)
            raw.expect(INPUT_BROKER_ANYKEY, 'a');
        else
            assert(raw.received.empty());
        const auto after = Wire.countReads;
        assert(module.runOnce() == (hasKey ? 249 : 119999) && Wire.countReads == after);
        assert(module.repeats == (hasKey ? 0u : 1u));
    }
    std::cout << "Reminder deadline after GPIO wake, real queued keyboard input and failed/empty FIFO passed\n";
}
