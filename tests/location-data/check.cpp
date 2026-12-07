#include "graphics/PagerFamilyLocationData.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>

namespace location = graphics::PagerFamilyLocationData;
using location::Cache;
using location::Clock;
using location::Entry;
using location::Payload;
using location::Position;

constexpr uint32_t UTC = 1800000000;
constexpr uint64_t MONOTONIC_MS = (1ULL << 32) - 5000;
constexpr Clock NOW{UTC, MONOTONIC_MS};

const Entry &find(const Cache &cache, uint32_t sender)
{
    const auto &entries = cache.entries();
    const auto entry =
        std::find_if(entries.begin(), entries.end(), [sender](const Entry &item) { return item.sender == sender; });
    assert(entry != entries.end());
    return *entry;
}

bool has(const Cache &cache, uint32_t sender)
{
    return std::any_of(cache.entries().begin(), cache.entries().end(), [sender](const Entry &entry) {
        return entry.sender == sender;
    });
}

void checkWireFormat()
{
    const Position sent{-1, 0x01020304, 0x65010203};
    Payload payload{};
    assert(location::encode(sent, payload));
    const Payload expected{1, 0xff, 0xff, 0xff, 0xff, 0x04, 0x03, 0x02, 0x01, 0x03, 0x02, 0x01, 0x65};
    assert(payload == expected);
    Position decoded;
    assert(location::decode(payload.data(), payload.size(), decoded));
    assert(decoded.latitudeI == sent.latitudeI && decoded.longitudeI == sent.longitudeI && decoded.sampleUtc == sent.sampleUtc);
    assert(!location::decode(nullptr, payload.size(), decoded));
    for (std::size_t size = 0; size < payload.size(); ++size)
        assert(!location::decode(payload.data(), size, decoded));
    assert(!location::decode(payload.data(), payload.size() + 1, decoded));
    payload[0] = 2;
    assert(!location::decode(payload.data(), payload.size(), decoded));
    payload = expected;
    payload[4] = 0x7f;
    assert(!location::decode(payload.data(), payload.size(), decoded));
    assert(decoded.latitudeI == sent.latitudeI && decoded.longitudeI == sent.longitudeI && decoded.sampleUtc == sent.sampleUtc);
    payload = expected;
    assert(!location::encode({900000001, 0, UTC}, payload));
    assert(!location::encode({-900000001, 0, UTC}, payload));
    assert(!location::encode({0, 1800000001, UTC}, payload));
    assert(!location::encode({0, -1800000001, UTC}, payload));
    assert(!location::encode({0, 0, 0}, payload));
    assert(payload == expected);
    assert(location::encode({-900000000, 1800000000, UTC}, payload));
    assert(location::decode(payload.data(), payload.size(), decoded));
    assert(decoded.latitudeI == -900000000 && decoded.longitudeI == 1800000000);
    assert(location::encode({0, 0, UTC}, payload));
    assert(location::decode(payload.data(), payload.size(), decoded));
    assert(decoded.latitudeI == 0 && decoded.longitudeI == 0);
}

void checkAgeAndReplay()
{
    Cache cache;
    constexpr Position own{0, 0, UTC};
    constexpr Position inbound{10000000, 0, UTC - 280};
    assert(!cache.accept(1, inbound, NOW));
    cache.setScope(0x1234);
    assert(!cache.accept(0, inbound, NOW));
    assert(!cache.accept(UINT32_MAX, inbound, NOW));
    assert(!cache.accept(1, inbound, {0, MONOTONIC_MS}));
    assert(!cache.accept(1, {10000000, 0, UTC - 3601}, NOW));
    assert(!cache.accept(1, {10000000, 0, UTC + 6}, NOW));
    assert(cache.accept(1, inbound, NOW));
    const auto first = location::describe(find(cache, 1), &own, NOW);
    assert(first.ageSeconds == 280 && first.reportAgeSeconds == 0 && !first.stale && first.hasDistance);
    assert(first.distanceMeters == 111195 && std::strcmp(first.direction, "N") == 0);
    assert(!cache.accept(1, inbound, {UTC + 1, MONOTONIC_MS + 1000}));
    assert(!cache.accept(1, {20000000, 0, UTC - 281}, {UTC + 2, MONOTONIC_MS + 2000}));
    const auto stored = find(cache, 1);
    assert(stored.position.latitudeI == inbound.latitudeI && stored.receivedMs == MONOTONIC_MS && stored.ageAtReceipt == 280);
    const auto elapsed = location::describe(stored, &own, {0, MONOTONIC_MS + 19000});
    assert(elapsed.ageSeconds == 299 && !elapsed.stale && !elapsed.hasDistance);
    const auto stale = location::describe(stored, &own, {0, MONOTONIC_MS + 20000});
    assert(stale.ageSeconds == 300 && stale.stale && !stale.hasDistance);
    const auto utcAhead = location::describe(stored, &own, {UTC + 100, MONOTONIC_MS + 1000});
    assert(utcAhead.ageSeconds == 380 && utcAhead.reportAgeSeconds == 1 && utcAhead.stale && utcAhead.hasDistance);
    const auto rollback = location::describe(stored, &own, {UTC - 130, MONOTONIC_MS + 20000});
    assert(rollback.ageSeconds == 300 && rollback.stale && !rollback.hasDistance);
    const auto reboot = location::describe(stored, &own, {UTC, 1});
    assert(reboot.ageSeconds == location::UNKNOWN_AGE_SECONDS && reboot.reportAgeSeconds == location::UNKNOWN_AGE_SECONDS &&
           reboot.stale && !reboot.hasDistance);
    const auto extreme = location::describe(stored, &own, {UTC, UINT64_MAX});
    assert(extreme.stale && extreme.ageSeconds == location::UNKNOWN_AGE_SECONDS - 1);
    assert(cache.accept(1, {10000000, 0, UTC + 5}, NOW));
    assert(find(cache, 1).position.sampleUtc == UTC + 5 && find(cache, 1).ageAtReceipt == 0);
    assert(cache.accept(2, {0, 0, UTC - 3600}, NOW));
    const auto staleArrival = location::describe(find(cache, 2), &own, NOW);
    assert(staleArrival.ageSeconds == 3600 && staleArrival.stale && staleArrival.hasDistance);
}

void checkUntimedReports()
{
    Cache cache;
    constexpr Position own{0, 0, UTC};
    constexpr Position first{0, 10000000, 0};
    constexpr Position latest{10000000, 0, 0};
    assert(!cache.acceptUntimed(1, 41, first, NOW.monotonicMs));
    cache.setScope(1);
    assert(!cache.acceptUntimed(0, 41, first, NOW.monotonicMs));
    assert(!cache.acceptUntimed(UINT32_MAX, 41, first, NOW.monotonicMs));
    assert(!cache.acceptUntimed(1, 0, first, NOW.monotonicMs));
    assert(!cache.acceptUntimed(1, 41, own, NOW.monotonicMs));
    assert(!cache.acceptUntimed(1, 41, {900000001, 0, 0}, NOW.monotonicMs));
    assert(!cache.acceptUntimed(1, 41, {0, -1800000001, 0}, NOW.monotonicMs));

    assert(cache.acceptUntimed(1, 41, first, NOW.monotonicMs));
    const auto east = location::describe(find(cache, 1), &own, {UTC + 15, NOW.monotonicMs + 15000});
    assert(east.ageSeconds == location::UNKNOWN_AGE_SECONDS && east.stale && east.reportAgeSeconds == 15);
    assert(east.hasDistance && east.distanceMeters == 111195 && std::strcmp(east.direction, "E") == 0);
    const auto noOwnFix = location::describe(find(cache, 1), nullptr, {0, NOW.monotonicMs + 15000});
    assert(!noOwnFix.hasDistance && noOwnFix.reportAgeSeconds == 15);
    const auto staleOwnFix = location::describe(find(cache, 1), &own, {UTC + 300, NOW.monotonicMs + 300000});
    assert(!staleOwnFix.hasDistance && staleOwnFix.reportAgeSeconds == 300);

    const Clock next{UTC + 20, NOW.monotonicMs + 20000};
    assert(cache.accept(1, {0, 10000000, UTC}, next));
    assert(cache.acceptUntimed(1, 42, latest, next.monotonicMs + 1000));
    assert(!cache.acceptUntimed(1, 43, first, next.monotonicMs));
    assert(!cache.accept(1, {0, 10000000, UTC}, next));
    assert(!cache.accept(1, {0, 10000000, UTC - 1}, next));
    const auto north = location::describe(find(cache, 1), &own, {UTC + 25, NOW.monotonicMs + 25000});
    assert(north.stale && north.reportAgeSeconds == 4 && north.hasDistance && std::strcmp(north.direction, "N") == 0);

    cache.defer(1, {0, 0, UTC + 20}, NOW.monotonicMs + 22000);
    assert(!cache.finishDeferred({UTC + 25, NOW.monotonicMs + 25000}));
    assert(find(cache, 1).position.latitudeI == latest.latitudeI && find(cache, 1).position.sampleUtc == 0);
    assert(cache.accept(1, {0, 0, UTC + 20}, {UTC + 26, NOW.monotonicMs + 26000}));
    assert(location::describe(find(cache, 1), &own, {UTC + 26, NOW.monotonicMs + 26000}).ageSeconds == 6);

    cache.setScope(2);
    assert(!has(cache, 1));
    assert(cache.accept(1, {0, 0, UTC}, NOW));
}

void checkEvictedUntimedWatermark()
{
    Cache cache;
    cache.setScope(1);
    assert(cache.accept(1, {0, 0, UTC - 50}, NOW));
    assert(cache.acceptUntimed(1, 41, {0, 0, 0}, NOW.monotonicMs + 1000));
    for (uint32_t sender = 2; sender <= location::MAX_LOCATIONS; ++sender)
        assert(cache.accept(sender, {0, 0, UTC - 50 + sender}, NOW));
    assert(!cache.acceptUntimed(90, 41, {0, 0, 0}, NOW.monotonicMs));
    assert(cache.accept(90, {0, 0, UTC}, NOW));
    assert(!has(cache, 1) && has(cache, 90));
    assert(!cache.accept(1, {0, 0, UTC - 50}, NOW));
}

void checkBoundAndScope()
{
    Cache cache;
    constexpr uint64_t originalScope = 0x12345678;
    cache.setScope(originalScope);
    for (uint32_t sender = 1; sender <= location::MAX_LOCATIONS; ++sender)
        assert(cache.accept(sender, {0, 0, UTC - 100 + sender}, NOW));

    assert(!cache.accept(90, {0, 0, UTC - 100}, NOW));
    assert(cache.accept(90, {0, 0, UTC - 1}, NOW));
    assert(!has(cache, 1) && has(cache, 90));
    assert(!cache.accept(1, {0, 0, UTC - 99}, NOW));
    assert(!cache.accept(1, {0, 0, UTC - 100}, NOW));
    assert(cache.accept(1, {0, 0, UTC}, NOW));
    assert(has(cache, 1) && !has(cache, 2));
    assert(!cache.accept(2, {0, 0, UTC - 98}, NOW));
    cache.setScope(originalScope);
    assert(has(cache, 1));
    cache.setScope(originalScope | (1ULL << 40));
    assert(std::all_of(cache.entries().begin(), cache.entries().end(), [](const Entry &entry) { return !entry.sender; }));
    assert(cache.accept(2, {0, 0, UTC - 98}, NOW));
    cache.setScope(0);
    assert(!has(cache, 2));
    assert(!cache.accept(2, {0, 0, UTC}, NOW));
}

void checkDistanceAndOwnFix()
{
    Cache cache;
    cache.setScope(1);
    const Position from{0, 1799900000, UTC};
    const Position across{0, -1799900000, UTC};
    assert(cache.accept(1, across, NOW));
    const auto east = location::describe(find(cache, 1), &from, NOW);
    assert(east.hasDistance && east.distanceMeters == 2224 && std::strcmp(east.direction, "E") == 0);
    assert(cache.accept(2, from, NOW));
    const auto west = location::describe(find(cache, 2), &across, NOW);
    assert(west.hasDistance && west.distanceMeters == 2224 && std::strcmp(west.direction, "W") == 0);
    const auto nearby = location::describe(find(cache, 2), &from, NOW);
    assert(nearby.hasDistance && nearby.distanceMeters == 0 && nearby.direction[0] == '\0');
    constexpr Position staleOwn{0, 1799900000, UTC - 300};
    constexpr Position unknownOwn{0, 1799900000, 0};
    constexpr Position futureOwn{0, 1799900000, UTC + 6};
    for (const Position *unusable : {static_cast<const Position *>(nullptr), &staleOwn, &unknownOwn, &futureOwn}) {
        const auto remoteOnly = location::describe(find(cache, 1), unusable, NOW);
        assert(!remoteOnly.stale && !remoteOnly.hasDistance);
    }

    constexpr Position origin{0, 0, UTC};
    constexpr Position diagonal{10000000, 10000000, UTC};
    assert(cache.accept(3, diagonal, NOW));
    const auto northeast = location::describe(find(cache, 3), &origin, NOW);
    assert(northeast.hasDistance && northeast.distanceMeters == 157250 && std::strcmp(northeast.direction, "NE") == 0);

    constexpr Position antipodal{0, 1800000000, UTC};
    assert(cache.accept(4, antipodal, NOW));
    const auto opposite = location::describe(find(cache, 4), &origin, NOW);
    assert(opposite.hasDistance && opposite.distanceMeters == 20015114 && opposite.direction[0] == '\0');
}

void checkDeferredClock()
{
    Cache cache;
    cache.setScope(1);
    const Position fix{250000, 50000, UTC - 5};
    const Position staleOrReordered{100000, 70000, UTC - 6};
    cache.defer(42, fix, NOW.monotonicMs);
    cache.defer(42, staleOrReordered, NOW.monotonicMs + 5000);
    assert(find(cache, 42).position.sampleUtc == fix.sampleUtc);
    const auto deferred = location::describe(find(cache, 42), &fix, {UTC + 5, NOW.monotonicMs + 5000});
    assert(deferred.ageSeconds == location::UNKNOWN_AGE_SECONDS && deferred.reportAgeSeconds == location::UNKNOWN_AGE_SECONDS &&
           !deferred.hasDistance);
    assert(!cache.finishDeferred({UTC + 20, NOW.monotonicMs + 20000}));
    const auto validated = location::describe(find(cache, 42), &fix, {UTC + 20, NOW.monotonicMs + 20000});
    assert(validated.ageSeconds == 25 && validated.reportAgeSeconds == 20 && validated.hasDistance);

    cache.defer(43, fix, NOW.monotonicMs);
    cache.finishDeferred({UTC + 120, NOW.monotonicMs + 120000});
    assert(std::none_of(cache.entries().begin(), cache.entries().end(), [](const auto &entry) { return entry.sender == 43; }));
    cache.defer(44, {250000, 50000, UTC + 100}, NOW.monotonicMs);
    assert(cache.finishDeferred(NOW));
    assert(std::none_of(cache.entries().begin(), cache.entries().end(), [](const auto &entry) { return entry.sender == 44; }));
}

void checkHistory()
{
    Cache before;
    before.setScope(42);
    for (uint32_t sender = 1; sender <= location::MAX_LOCATIONS; ++sender)
        assert(before.accept(sender, {0, 0, UTC - 200 + sender}, NOW));
    assert(before.accept(location::MAX_LOCATIONS + 1, {-200000, -700000, UTC - 60}, NOW));
    assert(!has(before, 1));
    assert(before.acceptUntimed(2, 51, {200000, 700000, 0}, NOW.monotonicMs + 10));
    const auto contents = before.snapshot();
    assert(!contents.empty() && contents.size() <= 300);

    Cache after;
    assert(!after.restore(contents.data(), contents.size())); // Never restore without a validated scope.
    after.setScope(7);
    assert(after.restore(contents.data(), contents.size()));
    constexpr uint32_t lastSender = location::MAX_LOCATIONS + 1;
    assert(find(after, lastSender).position.latitudeI == -200000);
    assert(find(after, lastSender).position.sampleUtc == UTC - 60);
    assert(find(after, 2).position.sampleUtc == 0);
    const auto unaware = location::describe(find(after, lastSender), nullptr, {0, 5});
    assert(unaware.stale && unaware.ageSeconds == location::UNKNOWN_AGE_SECONDS &&
           unaware.reportAgeSeconds == location::UNKNOWN_AGE_SECONDS && !unaware.hasDistance);
    assert(!after.finishDeferred({0, 123000})); // Restored reports do not expire like unvalidated deferred packets.
    assert(has(after, lastSender));
    bool accepted = true;
    assert(!after.finishDeferred({UTC + 15, 130000}, &accepted) && !accepted);
    constexpr Position own{0, 0, UTC};
    const auto aged = location::describe(find(after, lastSender), &own, {UTC + 15, 130000});
    assert(aged.ageSeconds == 75 && aged.reportAgeSeconds == location::UNKNOWN_AGE_SECONDS && !aged.stale && aged.hasDistance);
    const auto agedMore = location::describe(find(after, lastSender), &own, {UTC, 131000});
    assert(agedMore.ageSeconds == 76 && agedMore.reportAgeSeconds == location::UNKNOWN_AGE_SECONDS);
    const auto restoredUntimed = location::describe(find(after, 2), &own, {UTC, 131000});
    assert(restoredUntimed.ageSeconds == location::UNKNOWN_AGE_SECONDS &&
           restoredUntimed.reportAgeSeconds == location::UNKNOWN_AGE_SECONDS && restoredUntimed.stale &&
           restoredUntimed.hasDistance);
    assert(!after.acceptUntimed(2, 51, {200000, 700000, 0}, 131000));
    assert(!after.accept(2, {0, 0, UTC - 198}, {UTC, 131000}));
    assert(!after.accept(1, {0, 0, UTC - 199}, {UTC, 131000})); // Evicted persisted replay floor.
    assert(!after.accept(lastSender, {-200000, -700000, UTC - 60}, {UTC, 131000}));

    for (size_t n = 0; n < contents.size(); ++n)
        assert(!after.restore(contents.data(), n));
    auto malformed = contents;
    malformed[0] = 2; // Unknown version.
    assert(!after.restore(malformed.data(), malformed.size()));
    malformed = contents;
    malformed[1] = 255; // More rows than the bound.
    assert(!after.restore(malformed.data(), malformed.size()));
    malformed = contents;
    std::copy_n(malformed.begin() + 6, 4, malformed.begin() + 6 + 24); // Duplicate sender.
    assert(!after.restore(malformed.data(), malformed.size()));
    malformed = contents;
    std::fill_n(malformed.begin() + 6 + 4, 4, 0x7f); // Invalid latitude.
    assert(!after.restore(malformed.data(), malformed.size()));
    assert(after.snapshot() == contents); // Rejected snapshots did not alter the active cache.

    assert(after.accept(lastSender, {500000, 700000, UTC}, {UTC + 20, 135000}));
    const auto live = location::describe(find(after, lastSender), &own, {UTC + 20, 135000});
    assert(live.ageSeconds == 20 && live.reportAgeSeconds == 0); // Normal receipt age resumes after a new packet.

    Cache deferred;
    deferred.setScope(42);
    deferred.defer(10, {0, 0, UTC}, NOW.monotonicMs);
    assert(deferred.snapshot().size() == 6); // Never store a timed report before checking trusted UTC.
    assert(!deferred.finishDeferred(NOW, &accepted) && accepted);
    assert(deferred.snapshot().size() > 6);
}

int main()
{
    checkWireFormat();
    checkAgeAndReplay();
    checkUntimedReports();
    checkEvictedUntimedWatermark();
    checkBoundAndScope();
    checkDistanceAndOwnFix();
    checkDeferredClock();
    checkHistory();
    std::cout << "Family location wire format, age/replay, history restore, cache scope, and compass checks passed\n";
}
