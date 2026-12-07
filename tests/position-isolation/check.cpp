#include "gps/FamilyGpsFix.h"
#include "gps/FamilyGpsPowerPolicy.h"
#include "TinyGPS++.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <string>

static uint64_t tick = 1000;
unsigned long millis() { return static_cast<unsigned long>(tick); }
static uint64_t familyGpsMonotonicMs() { return tick; }
time_t gm_mktime(const struct tm *tm);

namespace concurrency
{
struct Lock {};
struct LockGuard {
    explicit LockGuard(Lock *) {}
};
struct OSThread {
    bool enabled = true;
    static long tillRun(unsigned long) { return 5000; }
};
struct MainDelay {
    unsigned interrupts = 0;
    void interrupt() { ++interrupts; }
} mainDelay;
}

static bool gpsEnabled = true;
static bool familyGpsEnabled() { return gpsEnabled; }

class GPS : public concurrency::OSThread
{
  public:
    void captureFamilyGpsSentence();
    long tillRun(unsigned long time);
    TinyGPSPlus reader;
    concurrency::Lock familyFixLock;
    FamilyGpsFix familyFix;
    FamilyRmcStatus familyRmc;
    std::atomic<FamilyGpsDemand> familyTrackingRequested{FamilyGpsDemand::Idle};
    FamilyGpsDemand familyDemand = FamilyGpsDemand::Idle;
    bool familyFixUpdated = false;
    struct PublicPosition {
        int32_t latitude_i = 0;
        int32_t longitude_i = 0;
        uint32_t sats_in_view = 0;
    } p;
};

static GPS *gps = nullptr;

using NodeNum = uint32_t;
struct meshtastic_MeshPacket {};
struct PositionModule {
    meshtastic_MeshPacket *allocReply();
    int32_t runOnce();
    void sendOurPosition();
    void sendOurPosition(NodeNum, bool, uint8_t);
    void handleNewPosition();

    int32_t disable() { return 123; }
    bool ignoreRequest = false;
};

void setFamilyGpsTracking(bool tracking, bool continuous = true);
#include "production.inc"

static void feed(GPS &gps, const std::string &sentence, bool validChecksum = true)
{
    unsigned checksum = 0;
    for (unsigned char c : sentence)
        checksum ^= c;
    if (!validChecksum)
        checksum ^= 0xff;
    char suffix[8];
    std::snprintf(suffix, sizeof(suffix), "*%02X\r\n", checksum);
    unsigned captures = 0;
    for (char c : "$" + sentence + suffix) {
        gps.familyRmc.read(c);
        if (gps.reader.encode(c)) {
            ++captures;
            gps.captureFamilyGpsSentence();
        }
    }
    assert(captures == (validChecksum ? 1u : 0u));
    assert(gps.p.latitude_i == 0 && gps.p.longitude_i == 0);
    ++tick;
}

int main()
{
    using Availability = FamilyGpsAvailability;
    constexpr auto noSampleAge = FAMILY_GPS_NO_SAMPLE_AGE_MS;
    uint32_t age = 0;
    const auto expectSnapshot = [](Availability state, uint32_t age) {
        const auto sample = getFamilyGpsSnapshot();
        assert(sample.availability == state && sample.ageMs == age);
        if (state != Availability::Ready)
            assert(sample.latitudeI == 0 && sample.longitudeI == 0 && sample.sampleUtc == 0);
    };
    expectSnapshot(Availability::Disabled, noSampleAge);
    assert(getFamilyGpsShareSnapshot().availability == Availability::Disabled);
    setFamilyGpsTracking(true);
    assert(concurrency::mainDelay.interrupts == 0);

    GPS receiver;
    ::gps = &receiver;
    assert(receiver.tillRun(0) == 5000);
    expectSnapshot(Availability::Searching, noSampleAge);
    setFamilyGpsTracking(true);
    assert(concurrency::mainDelay.interrupts == 1 && receiver.tillRun(0) == 0);
    setFamilyGpsTracking(true);
    assert(concurrency::mainDelay.interrupts == 1);
    receiver.familyDemand = FamilyGpsDemand::Navigate;
    assert(receiver.tillRun(0) == 5000);
    setFamilyGpsTracking(true, false);
    assert(concurrency::mainDelay.interrupts == 2 && receiver.tillRun(0) == 0);
    receiver.familyDemand = FamilyGpsDemand::Share;
    assert(receiver.tillRun(0) == 5000);
    setFamilyGpsTracking(false);
    assert(concurrency::mainDelay.interrupts == 3 && receiver.tillRun(0) == 0);
    receiver.familyDemand = FamilyGpsDemand::Idle;
    gpsEnabled = false;
    setFamilyGpsTracking(true);
    assert(receiver.tillRun(0) == 5000);
    expectSnapshot(Availability::Disabled, noSampleAge);
    gpsEnabled = true;
    receiver.enabled = false;
    assert(receiver.tillRun(0) == 5000);
    receiver.enabled = true;

    GPS &gps = receiver;
    FamilyGpsSnapshot sample;
    auto read = [&](bool enabled = true) {
        sample = gps.familyFix.snapshot(tick, enabled);
        return sample.availability == Availability::Ready;
    };
    assert(!read() && !sample.stale && sample.nowUtc == 0);
    assert(sample.latitudeI == 0 && sample.longitudeI == 0 && sample.sampleUtc == 0);

    const std::string gga = "GNGGA,235959.00,0001.2000,S,00003.6000,W,1,08,0.9,0.0,M,0.0,M,,";
    const std::string invalidRmc = "GNRMC,235959.00,V,0001.2000,S,00003.6000,W,,,290224,,,N";
    const std::string validRmc = "GNRMC,235959.00,A,0001.2000,S,00003.6000,W,0.0,0.0,290224,,,A";
    feed(gps, gga);
    assert(!read() && !sample.stale);
    feed(gps, invalidRmc);
    assert(!read() && !sample.stale && sample.nowUtc == 0);
    feed(gps, validRmc, false);
    assert(!read() && !sample.stale);
    feed(gps, validRmc);
    assert(read() && !sample.stale && gps.familyFixUpdated);
    assert(sample.latitudeI == -200000 && sample.longitudeI == -600000 && sample.sampleUtc == 1709251199u);
    expectSnapshot(Availability::Ready, 1);
    gpsEnabled = false;
    expectSnapshot(Availability::Disabled, 1);
    gpsEnabled = true;
    assert(!read(false) && sample.stale && sample.nowUtc == 1709251199u && sample.sampleUtc == 0);
    assert(read() && !sample.stale);

    feed(gps, "GNGGA,000000.00,0001.2000,N,00003.6000,E,1,07,0.9,0.0,M,0.0,M,,");
    assert(read() && sample.latitudeI == -200000 && sample.sampleUtc == 1709251199u);
    gps.familyFixUpdated = false;
    feed(gps, "GNRMC,000000.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && !gps.familyFixUpdated && sample.latitudeI == -200000 && sample.sampleUtc == 1709251199u);
    tick += FamilyGpsFix::CAPTURE_INTERVAL_MS - 4;
    feed(gps, "GNRMC,000008.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && !gps.familyFixUpdated && sample.ageMs == FamilyGpsFix::CAPTURE_INTERVAL_MS);
    feed(gps, "GNRMC,000009.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && gps.familyFixUpdated && sample.latitudeI == 200000 && sample.longitudeI == 600000 &&
           sample.sampleUtc == 1709251209u);
    const uint64_t acquired = tick - 1;
    tick += 15000;
    gps.familyFixUpdated = false;
    feed(gps, "GNRMC,000009.00,A,0004.2000,S,00005.6000,W,0.0,0.0,010324,,,A");
    assert(read() && !gps.familyFixUpdated && sample.latitudeI == 200000 && sample.sampleUtc == 1709251209u);
    assert(gps.familyFix.availability(acquired + 30000, true, &age) == Availability::Ready && age == 30000);
    tick += 15000;
    assert(!read() && sample.stale && sample.nowUtc == 1709251239u);
    expectSnapshot(Availability::Searching, tick - acquired);
    auto share = getFamilyGpsShareSnapshot();
    assert(share.availability == Availability::Ready && share.ageMs == tick - acquired &&
           share.sampleUtc == 1709251209u && share.nowUtc == 1709251239u);
    feed(gps, "GNRMC,000009.00,A,0004.2000,S,00005.6000,W,0.0,0.0,010324,,,A");
    assert(!read() && sample.stale && !gps.familyFixUpdated);
    feed(gps, "GNRMC,000010.00,A,0004.2000,S,00005.6000,W,0.0,0.0,010324,,,A");
    assert(!read() && sample.stale && !gps.familyFixUpdated);

    feed(gps, "GNRMC,000039.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && sample.sampleUtc == 1709251239u);
    feed(gps, invalidRmc);
    assert(!read() && sample.stale && sample.nowUtc == 1709251239u);
    expectSnapshot(Availability::Searching, 2);
    share = getFamilyGpsShareSnapshot();
    assert(share.availability == Availability::Searching && share.sampleUtc == 0);
    // The cadence must never postpone invalidation or recovery.
    feed(gps, "GNRMC,000040.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && sample.sampleUtc == 1709251240u);
    feed(gps, "GNRMC,120000.00,A,0001.2000,N,00003.6000,E,0.0,0.0,290225,,,A");
    assert(!read() && sample.stale);
    feed(gps, "GNRMC,120000.00,A,9000.1000,S,18000.1000,W,0.0,0.0,010325,,,A");
    assert(!read() && sample.stale);

    auto nearRollover = (1ULL << 32) - 100;
    FamilyGpsFix clock;
    assert(clock.record(0, 0, 1709251200u, nearRollover));
    const uint64_t afterRollover = nearRollover + 2000;
    sample = clock.snapshot(afterRollover, true);
    assert(sample.availability == Availability::Ready && !sample.stale);
    assert(sample.latitudeI == 0 && sample.longitudeI == 0 && sample.sampleUtc == 1709251200u);
    assert(clock.time(afterRollover) == 1709251202u);
    assert(clock.availability(afterRollover, true, &age) == Availability::Ready && age == 2000);
    assert(clock.availability(nearRollover - 1, true, &age) == Availability::Searching && age == noSampleAge);
    assert(clock.availability(afterRollover + (1ULL << 32), true, &age) == Availability::Searching && age == noSampleAge - 1);
    assert(clock.time(nearRollover - 1) == 0);
    const auto maximumShare = FamilyGpsFix::SHARE_MAX_AGE_MS;
    assert(clock.snapshot(nearRollover + maximumShare, true).availability == Availability::Searching);
    share = clock.snapshot(nearRollover + maximumShare, true, maximumShare);
    assert(share.availability == Availability::Ready && share.ageMs == maximumShare && share.sampleUtc == 1709251200u &&
           share.nowUtc == 1709251320u);
    assert(clock.snapshot(nearRollover + maximumShare + 1, true, maximumShare).availability == Availability::Searching);
    assert(clock.snapshot(nearRollover + maximumShare, false, maximumShare).availability == Availability::Disabled);
    assert(!clock.record(-900000001, 0, 1709251203u, afterRollover));
    sample = clock.snapshot(afterRollover, true);
    assert(sample.availability == Availability::Searching && sample.stale);

    PositionModule position;
    assert(position.allocReply() == nullptr && position.ignoreRequest);
    assert(position.runOnce() == 123);
    position.sendOurPosition();
    position.sendOurPosition(1, true, 1);
    position.handleNewPosition();
    std::cout << "Family GNSS coherent UTC, 10-second capture, share-only two-minute freshness, and receive-only stock position checks passed.\n";
}
