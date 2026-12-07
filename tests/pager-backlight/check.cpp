#include "graphics/PagerBacklight.h"

#include <cassert>
#include <cstdint>
#include <iostream>

struct PulseDriver {
    bool level = false;
    bool critical = false;
    uint64_t elapsed = 0, edgeAt = 0, burstAt = 0;
    unsigned current = 0, pulses = 0, bursts = 0, operations = 0;

    void write(bool next)
    {
        ++operations;
        if (level == next)
            return;
        const auto duration = elapsed - edgeAt;
        if (next) {
            assert(critical);
            if (duration >= 2500)
                current = 16;
            else {
                assert(duration >= 1 && duration < 500 && current != 0);
                current = current == 1 ? 16 : current - 1;
                ++pulses;
            }
        } else if (critical)
            assert(duration >= 1);
        edgeAt = elapsed;
        level = next;
    }

    void waitUs(uint32_t us)
    {
        elapsed += us;
        if (!level && elapsed - edgeAt >= 2500)
            current = 0;
    }

    void beginPulses()
    {
        assert(!critical && !level && elapsed - edgeAt >= 2500);
        burstAt = elapsed;
        critical = true;
        ++bursts;
    }

    void endPulses()
    {
        assert(critical && level && elapsed - burstAt >= 30);
        assert(elapsed - burstAt <= 150); // no 3 ms reset delay with interrupts masked
        critical = false;
    }
};

using gpio_num_t = int;
constexpr int ST7796_BL = 42, GPIO_MODE_OUTPUT = 2, ESP_OK = 0;
struct gpio_config_t {
    uint64_t pin_bit_mask = 0;
    int mode = 0;
};
using portMUX_TYPE = int;
constexpr int portMUX_INITIALIZER_UNLOCKED = 0;
static bool selectedGpio, outputLatch, physicalPad;
static uint64_t timeUs;
static unsigned errors;

int gpio_set_level(gpio_num_t pin, unsigned level)
{
    assert(pin == ST7796_BL);
    outputLatch = level;
    if (selectedGpio)
        physicalPad = outputLatch;
    return ESP_OK;
}

int gpio_config(const gpio_config_t *config)
{
    assert(config->pin_bit_mask == 1ULL << ST7796_BL && config->mode == GPIO_MODE_OUTPUT);
    assert(!outputLatch); // Do not produce a startup flash when selecting the pin.
    selectedGpio = true;
    physicalPad = outputLatch;
    return ESP_OK;
}

void esp_rom_delay_us(uint32_t duration) { timeUs += duration; }
void portENTER_CRITICAL(portMUX_TYPE *lock) { assert(!*lock); *lock = 1; }
void portEXIT_CRITICAL(portMUX_TYPE *lock) { assert(*lock); *lock = 0; }
#define LOG_ERROR(...) (++errors)
#include "gpio-adapter.inc"

void checkGpioAdapter()
{
    PagerBacklightOutput pins;
    graphics::PagerBacklight backlight;
    // Model GPIO42 starting as the alternate MTMS function, not GPIO.
    assert(!selectedGpio);
    pins.begin();
    assert(selectedGpio && !physicalPad && !errors);
    backlight.reset(pins);
    backlight.select(pins, 64);
    assert(!physicalPad);
    backlight.setAwake(pins, true);
    assert(physicalPad && timeUs >= 3030);
    backlight.setAwake(pins, false);
    assert(!physicalPad);
    backlight.setAwake(pins, true);
    assert(physicalPad && timeUs >= 6060);
}

int main()
{
    checkGpioAdapter();
    using graphics::PagerBacklight;
    static_assert(PagerBacklight::currentStep(0) == 0);
    static_assert(PagerBacklight::currentStep(1) == 1);
    static_assert(PagerBacklight::currentStep(64) == 4);
    static_assert(PagerBacklight::currentStep(172) == 11);
    static_assert(PagerBacklight::currentStep(254) == 16);

    PagerBacklight backlight;
    PulseDriver out;
    backlight.reset(out);
    backlight.select(out, 64);
    assert(!out.level && out.bursts == 0);
    backlight.setAwake(out, true);
    assert(out.level && out.current == 4 && out.pulses == 12 && out.bursts == 1);
    auto operations = out.operations;
    backlight.setAwake(out, true);
    backlight.select(out, 64);
    assert(out.operations == operations);

    backlight.select(out, 172);
    assert(out.current == 11 && out.pulses == 17 && out.bursts == 2);
    backlight.select(out, 254);
    assert(out.current == 16 && out.pulses == 17 && out.bursts == 3);
    backlight.setAwake(out, false);
    assert(!out.level);
    operations = out.operations;
    backlight.select(out, 64);
    assert(out.operations == operations);
    backlight.setAwake(out, true); // even a rapid off/on must reset the physical driver correctly
    assert(out.level && out.current == 4 && out.pulses == 29 && out.bursts == 4);
    backlight.setAwake(out, false);
    out.waitUs(3000);
    assert(!out.level && out.current == 0);
    backlight.setAwake(out, true);
    assert(out.current == 4);
    backlight.reset(out);
    assert(!out.level);
    backlight.setAwake(out, true);
    assert(out.current == 4);
    backlight.select(out, 0);
    assert(!out.level);
    backlight.select(out, 1);
    assert(out.current == 1);

    for (unsigned step = 2; step <= 16; ++step) {
        const auto brightness = static_cast<uint8_t>(step * 255 / 16);
        backlight.select(out, brightness);
        assert(out.current == step);
    }
    std::cout << "AW9364: GPIO42 mux, 16 current steps, display-off, wake restore and pulse timing passed\n";
}
