#include "graphics/PagerFamilyBrightness.h"
#include "graphics/PagerBacklight.h"
#include <cassert>
#include <iostream>

using namespace graphics::PagerFamilyBrightness;
using graphics::PagerFamilyLocationData::Coordinates;

int main()
{
    Policy policy;
    constexpr uint64_t span = Policy::NO_MOVEMENT_MS;
    const Coordinates first{380000000, -1200000000}, jitter{380000020, -1200000010}, away{380007000, -1200000000};
    const Coordinates invalid{INT32_MAX, 0};
    assert(level(Mode::Low) < level(Mode::Normal) && level(Mode::Normal) < level(Mode::Outdoor));
    using graphics::PagerBacklight;
    static_assert(PagerBacklight::currentStep(level(Mode::Low)) == 3);
    static_assert(PagerBacklight::currentStep(level(Mode::Normal)) == 4);
    static_assert(PagerBacklight::currentStep(level(Mode::Outdoor)) == 11);
    assert(fromSavedLevel(64) == Mode::Low && fromSavedLevel(172) == Mode::Normal && fromSavedLevel(254) == Mode::Outdoor);
    assert(fromSavedLevel(0) == Mode::Normal && fromSavedLevel(153) == Mode::Normal);
    for (auto mode : {Mode::Low, Mode::Normal, Mode::Outdoor})
        assert(fromSavedLevel(savedLevel(mode)) == mode);
    assert(policy.evaluate(Mode::Normal, 0, 40, nullptr, false).mode == Mode::Normal);
    assert(policy.evaluate(Mode::Normal, 1, 39, nullptr, false).reason == Reason::Battery);
    assert(policy.evaluate(Mode::Normal, 2, -1, nullptr, false).mode == Mode::Normal);
    assert(policy.evaluate(Mode::Low, 3, 99, nullptr, false).mode == Mode::Low);
    constexpr uint64_t start = UINT32_MAX - 2000ull;
    assert(policy.evaluate(Mode::Outdoor, start, 100, &first, false).mode == Mode::Outdoor);
    assert(policy.evaluate(Mode::Outdoor, start + 10, 39, &first, true).reason == Reason::Battery);
    assert(policy.evaluate(Mode::Outdoor, start + 20, 40, nullptr, false).reason == Reason::Home);
    assert(policy.evaluate(Mode::Outdoor, start + 30, 80, &invalid, false).reason == Reason::Home);
    assert(policy.evaluate(Mode::Outdoor, start + span - 1, 100, &jitter, false).mode == Mode::Outdoor);
    assert(policy.evaluate(Mode::Outdoor, start + span, 100, &jitter, false).reason == Reason::NoMovement);
    assert(policy.evaluate(Mode::Outdoor, start + span + 2, 100, &away, false).mode == Mode::Outdoor);
    assert(policy.evaluate(Mode::Outdoor, start + 2 * span + 2, -1, nullptr, false).reason == Reason::NoMovement);
    policy.reset();
    assert(policy.evaluate(Mode::Outdoor, start + 3 * span, 100, nullptr, false).mode == Mode::Outdoor);
    assert(policy.evaluate(Mode::Outdoor, start + 4 * span, 100, nullptr, false).reason == Reason::NoMovement);
    std::cout << "Brightness levels, 40% cap, Home, movement jitter, no-fix timeout, monotonic rollover and manual restart passed\n";
}
