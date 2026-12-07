// Model only the board services. The generated include contains doLightSleep, lsEnter and lsIdle.
#include <vector>

#define ARCH_ESP32 1
#define SLEEP_TIME 120
#define LOG_POWERFSM(...) ((void)0)
#define LOG_ERROR(...) ((void)0)
#define LOG_INFO(...) ((void)0)

namespace sleepCheck
{
enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_GPIO, ESP_SLEEP_WAKEUP_UART };
using esp_sleep_source_t = esp_sleep_wakeup_cause_t;
enum { EVENT_SERIAL_CONNECTED = 10, EVENT_PRESS, EVENT_WAKE_TIMER };
constexpr int ESP_OK = 0, ESP_PD_DOMAIN_RTC_PERIPH = 0, ESP_PD_OPTION_ON = 0, meshtastic_PowerMon_State_CPU_LightSleep = 0;
esp_sleep_wakeup_cause_t cause;
bool runASAP, radioReady;
uint32_t setupMs, irqAfterMs;
std::vector<uint32_t> timers;
std::vector<int> events;
ExternalNotificationModule *externalNotificationModule;

struct {
    struct { uint32_t ls_secs = 300; } power;
} config;
struct Display {
    bool on = true;
    void setOn(bool value) { on = value; }
} display, *screen = &display;
struct {
    void trigger(int event) { events.push_back(event); }
} powerFSM;
struct Power {
    void setState(int) {}
    void clearState(int) {}
    void setIntervalFromNow(int) {}
} boardPower, *powerMon = &boardPower, *power = &boardPower;
struct Led {
    void setPowerLED(bool) {}
} led, *statusLEDModule = &led;
struct {
    template <typename T> void notifyObservers(T) {}
} notifyLightSleep, notifyLightSleepEnd;
struct Console {
    void flush() {}
} serial, *console = &serial;
void delay(uint32_t ms) { now += ms; }
bool doPreflightSleep() { return radioReady; }
void waitEnterSleep(bool) { now += setupMs; }
void enableLoraInterrupt() {}
void esp_sleep_pd_config(int, int) {}
int esp_sleep_enable_gpio_wakeup() { return ESP_OK; }
int esp_sleep_enable_timer_wakeup(uint64_t us) {
    assert(us && us % 1000 == 0);
    timers.push_back(static_cast<uint32_t>(us / 1000));
    return ESP_OK;
}
int esp_light_sleep_start() {
    now += cause == ESP_SLEEP_WAKEUP_GPIO ? std::min(irqAfterMs, timers.back()) : timers.back();
    return ESP_OK;
}
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause() { return cause; }
esp_sleep_wakeup_cause_t doLightSleep(uint64_t sleepMsec, const uint32_t *deadlineMs = nullptr);
#include "reminder-sleep.inc"

void enter(ExternalNotificationModule &notifications) {
    externalNotificationModule = &notifications;
    display.on = true;
    setupMs = irqAfterMs = 0;
    timers.clear();
    events.clear();
    runASAP = false;
    radioReady = true;
    cause = ESP_SLEEP_WAKEUP_TIMER;
    lsEnter();
    assert(!display.on);
}
} // namespace sleepCheck

void testSleepingPager()
{
    using namespace sleepCheck;
    for (const uint32_t start : {0u, UINT32_MAX - 80000u}) {
        resetSettings();
        ExternalNotificationModule notifications;
        now = start;
        notifications.notifyFamilyMessage({100, 1}, false);
        assert(notifications.runOnce() == REPEAT_MS);
        now += 63000;
        enter(notifications);
        setupMs = 250; // Inject time spent in sleep preparation and observers.
        lsIdle();
        assert(timers == std::vector<uint32_t>{56750} && now == start + REPEAT_MS);
        assert(!display.on && events.empty() && secsSlept == 0 && drv.starts == 1);
        // If PowerFSM gets CPU first at the deadline it must yield to the alert task.
        lsIdle();
        assert(timers.size() == 1 && notifications.runOnce() == REPEAT_MS && drv.starts == 2);
        setupMs = 0;
        lsIdle();
        assert((timers == std::vector<uint32_t>{56750, 63000, 100}) && secsSlept == 120);
        lsIdle();
        assert((timers == std::vector<uint32_t>{56750, 63000, 100, 56900}) && now == start + 2 * REPEAT_MS);
        assert(!display.on && events.empty() && notifications.runOnce() == REPEAT_MS && drv.starts == 3);
        notifications.familyConversationRead();
        assert(notifications.runOnce() == INT32_MAX);
    }

    resetSettings();
    ExternalNotificationModule cancelled;
    cancelled.notifyFamilyMessage({100, 2}, false);
    cancelled.runOnce();
    now = 63000;
    enter(cancelled);
    reminder::onLocalInput();
    cancelled.familyConversationRead();
    lsIdle();
    assert((timers == std::vector<uint32_t>{120000, 100}) && secsSlept == 120 && !cancelled.pending());
    assert(cancelled.runOnce() == INT32_MAX && drv.starts == 1);

    resetSettings();
    ExternalNotificationModule interrupted;
    interrupted.notifyFamilyMessage({100, 3}, false);
    interrupted.runOnce();
    now = 63000;
    enter(interrupted);
    cause = ESP_SLEEP_WAKEUP_GPIO;
    irqAfterMs = 5000;
    lsIdle();
    assert(now == 68000 && timers.size() == 1 && secsSlept == 0 && runASAP);
    assert(events == std::vector<int>{EVENT_WAKE_TIMER} && interrupted.runOnce() == 52000 && drv.starts == 1);

    resetSettings();
    mode = alerts::Mode::Sound;
    ExternalNotificationModule sound;
    enter(sound);
    audio.busy = true;
    sound.notifyFamilyMessage({100, 4}, false);
    // At entry the main loop may owe the I2S owner samples even if the radio vetoes sleep.
    radioReady = false;
    lsIdle();
    assert(now == 0 && timers.empty() && sound.runOnce() == i2sPlaybackPollMs);
    audio.busy = false;
    assert(sound.runOnce() == REPEAT_MS);
    radioReady = true;
    lsIdle(); // Exact coincidence with the usual 120-second LED heartbeat.
    assert(timers == std::vector<uint32_t>{120000} && secsSlept == 120);
    audio.busy = true;
    assert(sound.runOnce() == i2sPlaybackPollMs && audio.starts == 2);
    now += i2sPlaybackPollMs;
    lsIdle();
    assert(timers.size() == 1 && !display.on && events.empty());
    audio.busy = false;
    assert(sound.runOnce() == REPEAT_MS - i2sPlaybackPollMs);
    sound.familyConversationRead();
    lsIdle();
    assert((timers == std::vector<uint32_t>{120000, 120000, 100}));

    resetSettings();
    ExternalNotificationModule overdue;
    overdue.notifyFamilyMessage({100, 5}, false);
    overdue.runOnce();
    now = REPEAT_MS - 2;
    enter(overdue);
    setupMs = 4;
    lsIdle();
    assert(timers == std::vector<uint32_t>{1} && now == REPEAT_MS + 3);
    assert(overdue.runOnce() == REPEAT_MS && drv.starts == 2);
}
