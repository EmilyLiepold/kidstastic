#include "gps/GPS.h"
#include "graphics/PagerFamilyHome.h"
#include "graphics/PagerFamilyHomeStore.h"
#include "graphics/PagerFamilyLocationData.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <optional>

namespace Home = graphics::PagerFamilyHome;
namespace Store = graphics::PagerFamilyHomeStore;
namespace Data = graphics::PagerFamilyLocationData;

namespace
{

constexpr uint32_t TEST_UTC = 1700000000;
FamilyGpsFix gpsFix;
uint64_t nowMs = 0;
bool enabled = true;
bool invalidSample = false;
bool storageOk = true;
unsigned writes = 0;
std::optional<Store::Coordinates> saved;

} // namespace

FamilyGpsAvailability getFamilyGpsAvailability(uint32_t *ageMs)
{
    return gpsFix.availability(nowMs, enabled, ageMs);
}

bool getFamilyGpsFix(int32_t &latitudeI, int32_t &longitudeI, uint32_t &unixTime, bool *stale)
{
    if (!gpsFix.get(nowMs, enabled, latitudeI, longitudeI, unixTime, stale))
        return false;
    if (invalidSample)
        latitudeI = 900000001;
    return true;
}

uint32_t getFamilyGpsTime()
{
    return gpsFix.time(nowMs);
}

bool Store::read(Coordinates &coordinates)
{
    if (!saved)
        return false;
    coordinates = *saved;
    return true;
}

bool Store::write(const Coordinates &coordinates)
{
    assert(Data::validCoordinates({coordinates.latitudeI, coordinates.longitudeI}));
    ++writes;
    if (!storageOk)
        return false;
    saved = coordinates;
    return true;
}

bool Store::clear()
{
    if (!storageOk)
        return false;
    saved.reset();
    return true;
}

int main()
{
    assert(!Home::view().saved && Home::view().fix == Home::Fix::NoFix);
    assert(Home::saveCurrent() == Home::SaveResult::NoFix && writes == 0);
    enabled = false;
    assert(Home::saveCurrent() == Home::SaveResult::Disabled && writes == 0);
    enabled = true;

    assert(gpsFix.record(0, 0, TEST_UTC, nowMs));
    assert(Home::view().fix == Home::Fix::Ready && !Home::view().hasDistance);
    invalidSample = true;
    assert(Home::saveCurrent() == Home::SaveResult::NoFix && writes == 0);
    invalidSample = false;
    assert(Home::saveCurrent() == Home::SaveResult::Saved && writes == 1 && saved);
    assert(saved->latitudeI == 0 && saved->longitudeI == 0);

    auto status = Home::view();
    assert(status.saved && status.fix == Home::Fix::Ready && status.hasDistance && status.nearby);
    assert(status.distanceMeters == 0 && !*status.direction);
    nowMs = 1000;
    assert(gpsFix.record(1000, 0, TEST_UTC + 1, nowMs));
    status = Home::view();
    assert(status.hasDistance && status.nearby && status.distanceMeters == 11 && !*status.direction);
    nowMs = 2000;
    assert(gpsFix.record(3000, 0, TEST_UTC + 2, nowMs));
    status = Home::view();
    assert(status.hasDistance && !status.nearby && status.distanceMeters == 33);
    assert(std::strcmp(status.direction, "S") == 0);

    nowMs += FamilyGpsFix::MAX_AGE_MS + 1;
    status = Home::view();
    assert(status.saved && status.fix == Home::Fix::Stale && !status.hasDistance && !*status.direction);
    assert(Home::saveCurrent() == Home::SaveResult::Stale && writes == 1);
    assert(Home::view().saved);

    assert(gpsFix.record(4000, 0, TEST_UTC + 32, nowMs));
    storageOk = false;
    assert(Home::saveCurrent() == Home::SaveResult::Failed && saved->latitudeI == 0);
    assert(!Home::clear() && Home::view().saved);
    storageOk = true;
    assert(Home::saveCurrent() == Home::SaveResult::Saved && saved->latitudeI == 4000 && saved->longitudeI == 0);
    assert(Home::view().nearby);

    gpsFix = {};
    status = Home::view();
    assert(status.saved && status.fix == Home::Fix::NoFix && !status.hasDistance && !*status.direction);
    assert(Home::clear() && Home::clear() && !Home::view().saved);
    assert(!Data::navigate({-900000001, 0}, {0, 0}).hasDistance);
    assert(!Data::navigate({0, 0}, {0, 1800000001}).hasDistance);
    const auto acrossDateLine = Data::navigate({0, 1799990000}, {0, -1799990000});
    assert(acrossDateLine.hasDistance && acrossDateLine.distanceMeters == 222);
    assert(std::strcmp(acrossDateLine.direction, "E") == 0);

    std::cout << "Home local fix validity, freshness, range, replacement, and clear checks passed\n";
}
