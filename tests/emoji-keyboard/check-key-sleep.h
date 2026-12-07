// Exercise the real ESP32 sleep entry, controller registers, raw FIFO, and broker.
// A GPIO wake needs both an armed ESP32 pin and an asserted keypad interrupt.
namespace keySleep
{
enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_UNDEFINED, ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_GPIO };
using gpio_num_t = int;
enum { ESP_OK, ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON, GPIO_INTR_LOW_LEVEL };
#define ROTARY_PRESS 7
#define LOG_INFO(...) ((void)0)
Keyboard *cardKbI2cImpl = &keyboard;
bool runASAP, armedKey, armedWheel, radioWake, useRadio;
esp_sleep_wakeup_cause_t cause;
uint8_t keyInSleep;
unsigned entries;
uint64_t timerUs;
struct ObserverCounter {
    unsigned calls = 0;
    template <typename T> void notifyObservers(T) { ++calls; }
} notifyLightSleep, notifyLightSleepEnd;
struct {
    void flush() {}
} serial, *console = &serial;
struct {
    void setIntervalFromNow(int ms) { assert(ms == 0); }
} regulator, *power = &regulator;
void waitEnterSleep(bool) {}
void esp_sleep_pd_config(int, int) {}
void enableLoraInterrupt()
{
    radioWake = true;
}
int esp_sleep_enable_gpio_wakeup()
{
    return ESP_OK;
}
int esp_sleep_enable_timer_wakeup(uint64_t us)
{
    timerUs = us;
    return ESP_OK;
}
void gpio_wakeup_enable(gpio_num_t pin, int level)
{
    assert(level == GPIO_INTR_LOW_LEVEL && (pin == KB_INT || pin == ROTARY_PRESS));
    if (pin == KB_INT) {
        assert(!keyIsr);
        keyWakeLevel = true;
    }
    (pin == KB_INT ? armedKey : armedWheel) = true;
}
void gpio_wakeup_disable(gpio_num_t pin)
{
    if (pin == KB_INT)
        keyWakeLevel = false;
    (pin == KB_INT ? armedKey : armedWheel) = false;
}
int esp_light_sleep_start()
{
    assert(armedWheel && radioWake && timerUs);
    ++entries;
    if (keyInSleep)
        Wire.key(keyInSleep);
    cause = useRadio || (armedKey && digitalRead(KB_INT) == LOW) ? ESP_SLEEP_WAKEUP_GPIO : ESP_SLEEP_WAKEUP_TIMER;
    return ESP_OK;
}
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause()
{
    return cause;
}
#include "light-sleep.inc"
#undef ROTARY_PRESS
#undef LOG_INFO
} // namespace keySleep

void checkLightSleepKey(Events &raw)
{
    using namespace keySleep;
    composeScope = 0;
    display.awake = false;
    keyboardIntLevel = HIGH;
    Wire.configRegister = 0x20; // Keep unrelated configuration.
    const auto cfgWrites = Wire.configWrites;
    keyInSleep = down(enter);
    const auto beforeWake = powerFSM.triggers;
    const auto expedited = keyboard.expedited;
    assert(doLightSleep(120000, nullptr) == ESP_SLEEP_WAKEUP_GPIO);
    assert(Wire.configRegister == 0x21 && Wire.configWrites == cfgWrites + 1 && Wire.fifo.size() == 1);
    assert(!armedKey && !armedWheel && timerUs == 120000000 && keyboard.expedited == expedited + 1);
    poll(nowMs + 1);
    assert(powerFSM.triggers == beforeWake + 1 && raw.received.empty());
    display.awake = true;
    poll(nowMs + 10, {enter});
    assert(raw.received.empty());
    poll(nowMs + 30, {down(a), a});
    raw.expect(INPUT_BROKER_ANYKEY, 'a');

    // A pending event goes to the normal worker without entering or detaching for sleep.
    keyInSleep = 0;
    Wire.key(down(a));
    const auto slept = entries;
    assert(doLightSleep(100, nullptr) == ESP_SLEEP_WAKEUP_UNDEFINED);
    assert(entries == slept && notifyLightSleep.calls == notifyLightSleepEnd.calls && keyboard.expedited == expedited + 2);
    poll(nowMs + 1, {a});
    raw.expect(INPUT_BROKER_ANYKEY, 'a');

    // A latched INT with an empty FIFO is cleared. Recheck the FIFO across W1C.
    Wire.keyLatched = true;
    Wire.keyDuringClear = down(a);
    assert(doLightSleep(120000, nullptr) == ESP_SLEEP_WAKEUP_UNDEFINED && Wire.fifo.size() == 1);
    poll(nowMs + 1, {a});
    raw.expect(INPUT_BROKER_ANYKEY, 'a');
    Wire.keyLatched = true;
    assert(doLightSleep(100, nullptr) == ESP_SLEEP_WAKEUP_TIMER && !Wire.keyLatched);
    assert(Wire.configWrites == cfgWrites + 1);

    // A stuck INT or failed I2C setup must preserve the other wake sources and timeouts.
    keyboardIntLevel = LOW;
    assert(doLightSleep(120000, nullptr) == ESP_SLEEP_WAKEUP_TIMER);
    keyboardIntLevel = HIGH;
    Wire.configRegister = 0;
    Wire.ignoreConfigWrite = true;
    keyInSleep = down(a);
    assert(doLightSleep(120000, nullptr) == ESP_SLEEP_WAKEUP_TIMER);
    Wire.ignoreConfigWrite = false;
    poll(nowMs + 300, {a}); // Ordinary timed polling still finds it.
    raw.expect(INPUT_BROKER_ANYKEY, 'a');
    keyInSleep = 0;
    for (bool badCount : {false, true}) {
        Wire.failConfigRead = !badCount;
        Wire.failCountRead = badCount;
        useRadio = true;
        const auto prior = keyboard.expedited;
        assert(doLightSleep(2000, nullptr) == ESP_SLEEP_WAKEUP_GPIO && keyboard.expedited == prior);
        useRadio = Wire.failConfigRead = false;
    }
    // A corrupted count above the physical ten-record capacity cannot veto every sleep.
    Wire.fifo.assign(15, 0);
    assert(doLightSleep(100, nullptr) == ESP_SLEEP_WAKEUP_TIMER);
    Wire.fifo.clear();
    assert(notifyLightSleep.calls == notifyLightSleepEnd.calls && raw.received.empty());
    std::cout << "Cold key interrupt, physical wake, pending FIFO, W1C race, I2C failure and stuck IRQ passed\n";
}
