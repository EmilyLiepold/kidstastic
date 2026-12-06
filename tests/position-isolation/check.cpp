#include "gps/FamilyGpsFix.h"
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
    std::atomic<bool> familyTrackingRequested{false};
    bool familyTracking = false;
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
    assert(getFamilyGpsAvailability(&age) == Availability::Disabled && age == noSampleAge);
    setFamilyGpsTracking(true);
    assert(concurrency::mainDelay.interrupts == 0);

    GPS receiver;
    ::gps = &receiver;
    assert(receiver.tillRun(0) == 5000);
    assert(getFamilyGpsAvailability(&age) == Availability::Searching && age == noSampleAge);
    setFamilyGpsTracking(true);
    assert(concurrency::mainDelay.interrupts == 1 && receiver.tillRun(0) == 0);
    setFamilyGpsTracking(true);
    assert(concurrency::mainDelay.interrupts == 1);
    receiver.familyTracking = true;
    assert(receiver.tillRun(0) == 5000);
    setFamilyGpsTracking(false);
    assert(concurrency::mainDelay.interrupts == 2 && receiver.tillRun(0) == 0);
    receiver.familyTracking = false;
    gpsEnabled = false;
    setFamilyGpsTracking(true);
    assert(receiver.tillRun(0) == 5000 && getFamilyGpsAvailability(&age) == Availability::Disabled && age == noSampleAge);
    gpsEnabled = true;
    receiver.enabled = false;
    assert(receiver.tillRun(0) == 5000);
    receiver.enabled = true;

    GPS &gps = receiver;
    constexpr int32_t sentinel = -1;
    int32_t latitude = sentinel, longitude = sentinel;
    uint32_t timestamp = 7;
    bool stale = true;
    auto read = [&] (bool enabled = true) {
        return gps.familyFix.get(tick, enabled, latitude, longitude, timestamp, &stale);
    };
    assert(!read() && !stale && gps.familyFix.time(tick) == 0);
    assert(latitude == sentinel && longitude == sentinel && timestamp == 7);

    const std::string gga = "GNGGA,235959.00,0001.2000,S,00003.6000,W,1,08,0.9,0.0,M,0.0,M,,";
    const std::string invalidRmc = "GNRMC,235959.00,V,0001.2000,S,00003.6000,W,,,290224,,,N";
    const std::string validRmc = "GNRMC,235959.00,A,0001.2000,S,00003.6000,W,0.0,0.0,290224,,,A";
    feed(gps, gga);
    assert(!read() && !stale);
    feed(gps, invalidRmc);
    assert(!read() && !stale && gps.familyFix.time(tick) == 0);
    feed(gps, validRmc, false);
    assert(!read() && !stale);
    feed(gps, validRmc);
    assert(read() && !stale && gps.familyFixUpdated);
    assert(latitude == -200000 && longitude == -600000 && timestamp == 1709251199u);
    assert(getFamilyGpsAvailability(&age) == Availability::Ready && age == 1);
    gpsEnabled = false;
    assert(getFamilyGpsAvailability(&age) == Availability::Disabled && age == 1);
    gpsEnabled = true;
    assert(!read(false) && stale && gps.familyFix.time(tick) == timestamp);
    assert(read() && !stale);

    feed(gps, "GNGGA,000000.00,0001.2000,N,00003.6000,E,1,07,0.9,0.0,M,0.0,M,,");
    assert(read() && latitude == -200000 && timestamp == 1709251199u);
    feed(gps, "GNRMC,000000.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && latitude == 200000 && longitude == 600000 && timestamp == 1709251200u);
    const uint64_t acquired = tick - 1;
    tick += 15000;
    gps.familyFixUpdated = false;
    feed(gps, "GNRMC,000000.00,A,0004.2000,S,00005.6000,W,0.0,0.0,010324,,,A");
    assert(read() && !gps.familyFixUpdated && latitude == 200000 && timestamp == 1709251200u);
    assert(gps.familyFix.availability(acquired + 30000, true, &age) == Availability::Ready && age == 30000);
    tick += 15000;
    assert(!read() && stale && gps.familyFix.time(tick) == 1709251230u);
    assert(getFamilyGpsAvailability(&age) == Availability::Searching && age == tick - acquired);
    feed(gps, "GNRMC,000000.00,A,0004.2000,S,00005.6000,W,0.0,0.0,010324,,,A");
    assert(!read() && stale && !gps.familyFixUpdated);
    feed(gps, "GNRMC,000001.00,A,0004.2000,S,00005.6000,W,0.0,0.0,010324,,,A");
    assert(!read() && stale && !gps.familyFixUpdated);

    feed(gps, "GNRMC,000030.00,A,0001.2000,N,00003.6000,E,0.0,0.0,010324,,,A");
    assert(read() && timestamp == 1709251230u);
    feed(gps, invalidRmc);
    assert(!read() && stale && gps.familyFix.time(tick) == 1709251230u);
    assert(getFamilyGpsAvailability(&age) == Availability::Searching && age == 2);
    feed(gps, "GNRMC,120000.00,A,0001.2000,N,00003.6000,E,0.0,0.0,290225,,,A");
    assert(!read() && stale);
    feed(gps, "GNRMC,120000.00,A,9000.1000,S,18000.1000,W,0.0,0.0,010325,,,A");
    assert(!read() && stale);

    auto nearRollover = (1ULL << 32) - 100;
    FamilyGpsFix clock;
    assert(clock.record(0, 0, 1709251200u, nearRollover));
    const uint64_t afterRollover = nearRollover + 2000;
    assert(clock.get(afterRollover, true, latitude, longitude, timestamp, &stale) && !stale);
    assert(latitude == 0 && longitude == 0 && timestamp == 1709251200u);
    assert(clock.time(afterRollover) == 1709251202u);
    assert(clock.availability(afterRollover, true, &age) == Availability::Ready && age == 2000);
    assert(clock.availability(nearRollover - 1, true, &age) == Availability::Searching && age == noSampleAge);
    assert(clock.availability(afterRollover + (1ULL << 32), true, &age) == Availability::Searching && age == noSampleAge - 1);
    assert(clock.time(nearRollover - 1) == 0);
    assert(!clock.record(-900000001, 0, 1709251203u, afterRollover));
    assert(!clock.get(afterRollover, true, latitude, longitude, timestamp, &stale) && stale);

    PositionModule position;
    assert(position.allocReply() == nullptr && position.ignoreRequest);
    assert(position.runOnce() == 123);
    position.sendOurPosition();
    position.sendOurPosition(1, true, 1);
    position.handleNewPosition();
    std::cout << "Family GNSS coherent UTC, freshness, and receive-only stock position checks passed.\n";
}
