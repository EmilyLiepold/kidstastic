#include "gps/FamilyGpsPowerPolicy.h"
#include <cassert>
#include <iostream>

using Demand = FamilyGpsDemand;
using Policy = FamilyGpsPowerPolicy;

#include "gps/FamilyGpsFix.h"
enum GpsPowerState { GPS_ACTIVE, GPS_SOFTSLEEP };
constexpr int32_t GPS_THREAD_INTERVAL = 80;
static uint64_t monotonic;
static FamilyGpsSnapshot gpsSample;
uint64_t familyGpsMonotonicMs() { return monotonic; }
FamilyGpsSnapshot getFamilyGpsShareSnapshot() { return gpsSample; }

struct GPS {
    int32_t runFamilyGpsPowerPolicy(FamilyGpsDemand demand);
    void up() { ++wakes; powerState = GPS_ACTIVE; }
    bool whileActive() { ++polls; return false; }
    void setConnected() {}
    bool lookForTime() { return false; }
    bool lookForLocation() { return false; }
    void publishUpdate() {}
    void setPowerState(GpsPowerState state, uint32_t duration)
    {
        assert(state == GPS_SOFTSLEEP && duration == 0);
        ++sleeps;
        powerState = state;
    }
    Policy familyPower;
    GpsPowerState powerState = GPS_ACTIVE;
    bool gotTime = false, hasValidLocation = false, shouldPublish = false;
    unsigned wakes = 0, sleeps = 0, polls = 0;
};

#define PROGMEM
#include "gps-power-production.inc"

void checkDriver()
{
    assert(sizeof(_message_PMREQ_10) == 16 && _message_PMREQ_10[8] == 6 && _message_PMREQ_10[12] == 8);
    GPS gps;
    gpsSample = {FamilyGpsAvailability::Ready, 10000, 2000, 1200000, 1300000, 1990};
    assert(gps.runFamilyGpsPowerPolicy(Demand::Idle) == Policy::WAIT_FOR_INPUT);
    assert(gps.sleeps == 1 && gps.wakes == 0 && gps.polls == 1);
    monotonic = 1000;
    assert(gps.runFamilyGpsPowerPolicy(Demand::Share) == 50000);
    assert(gps.sleeps == 1 && gps.wakes == 0 && gps.polls == 1);
    monotonic = 51000;
    gpsSample.ageMs = 61000;
    assert(gps.runFamilyGpsPowerPolicy(Demand::Share) == GPS_THREAD_INTERVAL);
    assert(gps.sleeps == 1 && gps.wakes == 1 && gps.polls == 1);
    gpsSample.ageMs = 5;
    assert(gps.runFamilyGpsPowerPolicy(Demand::Share) == 59995);
    assert(gps.sleeps == 2 && gps.wakes == 1 && gps.polls == 2);
    assert(gps.runFamilyGpsPowerPolicy(Demand::Navigate) == GPS_THREAD_INTERVAL);
    assert(gps.sleeps == 2 && gps.wakes == 2);
    assert(gps.runFamilyGpsPowerPolicy(Demand::Idle) == Policy::WAIT_FOR_INPUT);
    assert(gps.sleeps == 3);
}

int main()
{
    checkDriver();
    // Use times spanning the legacy 32-bit millis() rollover.
    const uint64_t start = UINT32_MAX - 30000ull;
    constexpr uint32_t missing = UINT32_MAX;
    Policy bootstrap;
    assert(bootstrap.decide(start, Demand::Idle, true, false, missing).keepAwake);
    auto next = bootstrap.decide(start + Policy::CLOCK_SEARCH_MS, Demand::Idle, true, false, missing);
    assert(!next.keepAwake && next.waitMs == Policy::CLOCK_RETRY_MS);
    const auto retry = start + Policy::CLOCK_SEARCH_MS + Policy::CLOCK_RETRY_MS;
    next = bootstrap.decide(retry - 1, Demand::Idle, false, false, missing);
    assert(!next.keepAwake && next.waitMs == 1);
    assert(bootstrap.decide(retry, Demand::Idle, false, false, missing).keepAwake);
    assert(bootstrap.decide(retry + 5, Demand::Idle, true, false, missing).keepAwake);
    next = bootstrap.decide(retry + 9000, Demand::Idle, true, true, 0);
    assert(!next.keepAwake && next.waitMs == Policy::WAIT_FOR_INPUT);
    next = bootstrap.decide(retry + 90000000, Demand::Idle, false, true, missing);
    assert(!next.keepAwake && next.waitMs == Policy::WAIT_FOR_INPUT);

    Policy usage;
    next = usage.decide(start, Demand::Share, false, true, 59000);
    assert(!next.keepAwake && next.waitMs == 1000);
    assert(usage.decide(start + 1000, Demand::Share, false, true, 60000).keepAwake);
    assert(usage.decide(start + 1010, Demand::Share, true, true, 60010).keepAwake);
    next = usage.decide(start + 3900, Demand::Share, true, true, 20);
    assert(!next.keepAwake && next.waitMs == 59980);
    next = usage.decide(start + 4000, Demand::Idle, false, true, 120);
    assert(!next.keepAwake && next.waitMs == Policy::WAIT_FOR_INPUT);
    assert(usage.decide(start + 5000, Demand::Navigate, false, true, 1120).keepAwake);
    assert(usage.decide(start + 100000, Demand::Navigate, true, true, missing).keepAwake);
    assert(usage.decide(start + 100100, Demand::Share, true, true, missing).keepAwake);
    next = usage.decide(start + 100100 + Policy::SHARE_SEARCH_MS, Demand::Share, true, true, missing);
    assert(!next.keepAwake && next.waitMs == Policy::SHARE_RETRY_MS);
    next = usage.decide(start + 100101 + Policy::SHARE_SEARCH_MS, Demand::Share, false, true, missing);
    assert(!next.keepAwake && next.waitMs == Policy::SHARE_RETRY_MS - 1);
    assert(!usage.decide(start + 146000, Demand::Idle, false, true, missing).keepAwake);
    assert(usage.decide(start + 146001, Demand::Share, false, true, missing).keepAwake);
    std::cout << "M10 standby policy: bounded clock bootstrap, recent-fix reuse, bounded share retry, and open navigation passed\n";
}
