#include "gps/GPS.h"
#include "graphics/PagerFamilyLocation.h"
#include "graphics/PagerFamilyHistoryStore.h"
#include "graphics/PagerFamilyLocationData.h"
#include "graphics/PagerFamilyStockPosition.h"
#include "mesh/Channels.h"
#include "mesh/Router.h"
#include <Preferences.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <esp_timer.h>
#include <iostream>
#include <mbedtls/md.h>
#include <pb_encode.h>

namespace location = graphics::PagerFamilyLocation;
namespace data = graphics::PagerFamilyLocationData;
namespace history = graphics::PagerFamilyHistoryStore;
namespace stock = graphics::PagerFamilyStockPosition;
using location::ShareStatus;

constexpr ChannelIndex PRIMARY = 0;
constexpr ChannelIndex FAMILY = 2;
constexpr ChannelIndex OTHER = 4;
constexpr uint32_t UTC = 1800000000;

meshtastic_LocalConfig config{};
meshtastic_User owner{};
Channels channels;
bool historyEnabled = false;
unsigned historyWrites = 0;
CryptoKey storedHistoryKey{};
history::Bytes storedHistory;

bool history::load(Record type, Bytes &bytes)
{
    assert(type == Record::Locations);
    const auto &key = channels.effectiveKeys.at(FAMILY);
    if (!historyEnabled || storedHistory.empty() || key.length != storedHistoryKey.length ||
        std::memcmp(key.bytes, storedHistoryKey.bytes, key.length))
        return false;
    bytes = storedHistory;
    return true;
}

bool history::save(Record type, const Bytes &bytes)
{
    assert(type == Record::Locations);
    if (!historyEnabled)
        return false;
    ++historyWrites;
    storedHistory = bytes;
    storedHistoryKey = channels.effectiveKeys.at(FAMILY);
    return true;
}
PacketPool packetPool;
Router radio;
Router *router = &radio;

data::Position gpsFix{0, 0, UTC};
uint32_t gpsUtc = UTC;
int64_t timerUs = 50000000;
bool haveFix = true;
bool staleFix = false;
bool gpsEnabled = true;
uint32_t fixAgeMs = 1750;
bool tracking = false;
void (*duringFix)() = nullptr;

FamilyGpsSnapshot getFamilyGpsSnapshot()
{
    if (duringFix)
        duringFix();
    FamilyGpsSnapshot sample;
    sample.nowUtc = gpsUtc;
    if (!gpsEnabled)
        return sample;
    sample.ageMs = haveFix || staleFix ? fixAgeMs : UINT32_MAX;
    sample.availability = haveFix ? FamilyGpsAvailability::Ready : FamilyGpsAvailability::Searching;
    sample.stale = staleFix;
    if (haveFix) {
        sample.latitudeI = gpsFix.latitudeI;
        sample.longitudeI = gpsFix.longitudeI;
        sample.sampleUtc = gpsFix.sampleUtc;
    }
    return sample;
}

// Deliberately leave the fake share snapshot able to report Ready beyond the limit:
// preview/send must enforce the age in addition to trusting availability.
FamilyGpsSnapshot getFamilyGpsShareSnapshot() { return getFamilyGpsSnapshot(); }
uint32_t getFamilyGpsTime() { return gpsUtc; }
void setFamilyGpsTracking(bool value) { tracking = value; }
int64_t esp_timer_get_time() { return timerUs; }

int Router::sendLocal(meshtastic_MeshPacket *packet, RxSource source)
{
    assert(packet == &pending && source == RX_SRC_LOCAL);
    if (queueResult != ERRNO_OK)
        return queueResult;
    if (beforeEncrypt)
        beforeEncrypt();
    assert(location::isPendingPosition(*packet) || beforeEncrypt);
    authorized = location::encryptionKey(*packet, appliedKey, appliedHash);
    if (!authorized)
        return meshtastic_Routing_Error_NO_CHANNEL;
    sent.push_back(*packet);
    return ERRNO_OK;
}

CryptoKey privateFixture(uint8_t seed)
{
    CryptoKey key;
    key.length = 16;
    for (uint8_t index = 0; index < key.length; ++index)
        key.bytes[index] = seed + 3 * index;
    return key;
}

template <std::size_t Size> CryptoKey copyKey(const uint8_t (&bytes)[Size])
{
    CryptoKey key;
    key.length = Size;
    std::copy(std::begin(bytes), std::end(bytes), key.bytes);
    return key;
}

void install(ChannelIndex index, const char *name, CryptoKey key)
{
    auto &channel = channels.slots.at(index);
    channel = {};
    channel.has_settings = true;
    channel.role = index == PRIMARY ? meshtastic_Channel_Role_PRIMARY : meshtastic_Channel_Role_SECONDARY;
    assert(std::strlen(name) < sizeof(channel.settings.name));
    std::strcpy(channel.settings.name, name);
    channel.settings.psk.size = key.length;
    std::copy_n(key.bytes, key.length, channel.settings.psk.bytes);
    channels.effectiveKeys.at(index) = key;
}

void resetChannels(const CryptoKey &key)
{
    channels = {};
    config.lora.tx_enabled = true;
    config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_US;
    config.network.enabled_protocols = 0;
    owner.is_licensed = false;
    install(FAMILY, "Family", key);
    location::channelChanged();
}

void bind(uint32_t textId, const CryptoKey &key, ChannelIndex channel = FAMILY, uint32_t from = LOCAL_NODE,
          uint32_t to = NODENUM_BROADCAST)
{
    meshtastic_MeshPacket text{};
    text.id = textId;
    text.from = from;
    text.to = to;
    text.channel = channel;
    text.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    text.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    text.want_ack = true;
    location::noteTextKey(text, key);
}

void checkPreference()
{
    assert(!location::shareEnabled() && location::preview(FAMILY) == ShareStatus::Off);
    assert(location::shareScope(FAMILY) == 0 && location::shareAfterText(FAMILY, 1, 1) == ShareStatus::Off);
    assert(!Preferences::hasStored && Preferences::writes == 0 && radio.sent.empty());
    Preferences::failOpen = true;
    assert(!location::setShareEnabled(true) && !location::shareEnabled() && Preferences::writes == 0);
    Preferences::failOpen = false;
    Preferences::failWrite = true;
    assert(!location::setShareEnabled(true) && !location::shareEnabled() && Preferences::writes == 1);
    Preferences::failWrite = false;
    assert(location::setShareEnabled(true) && location::shareEnabled() && Preferences::stored);
    assert(location::setShareEnabled(true) && Preferences::writes == 2);
    Preferences::failWrite = true;
    assert(!location::setShareEnabled(false) && location::shareEnabled() && Preferences::stored);
    Preferences::failWrite = false;
    location::setFinding(true);
    assert(tracking);
    location::setFinding(false);
    assert(!tracking);
}

void turnSharingOffAndOn()
{
    assert(location::setShareEnabled(false));
    assert(location::setShareEnabled(true));
}

void checkConsentRevocation(const CryptoKey &key)
{
    const uint64_t scope = location::shareScope(FAMILY);
    bind(84, key);
    turnSharingOffAndOn();
    assert(location::shareAfterText(FAMILY, scope, 84) == ShareStatus::Blocked);

    bind(85, key);
    duringFix = turnSharingOffAndOn;
    assert(location::shareAfterText(FAMILY, scope, 85) == ShareStatus::Blocked);
    duringFix = nullptr;

    bind(86, key);
    radio.beforeEncrypt = turnSharingOffAndOn;
    assert(location::shareAfterText(FAMILY, scope, 86) == ShareStatus::Blocked && !radio.authorized);
    radio.beforeEncrypt = nullptr;
    assert(location::shareEnabled() && radio.sent.empty());
}

void checkRadioTrackingCapacity(const CryptoKey &key)
{
    const auto scope = location::shareScope(FAMILY);
    for (uint32_t id = 100; id < 112; ++id) {
        bind(id, key);
        assert(location::shareAfterText(FAMILY, scope, id) == ShareStatus::Queued);
    }
    bind(112, key);
    assert(location::shareAfterText(FAMILY, scope, 112) == ShareStatus::QueueFailed);
    assert(location::transmissionStatus(100) == ShareStatus::Queued);
    location::onRadioResult(radio.sent.front().id, true);
    assert(location::transmissionStatus(100) == ShareStatus::Transmitted);
    bind(113, key);
    assert(location::shareAfterText(FAMILY, scope, 113) == ShareStatus::Queued);

    // Restore the ordinary scenario with an empty table and the same current Family key.
    radio.sent.clear();
    resetChannels(privateFixture(90));
    resetChannels(key);
}

meshtastic_MeshPacket checkSend(const CryptoKey &key)
{
    uint64_t scope = location::shareScope(FAMILY);
    uint32_t age = 0;
    assert(scope && location::preview(FAMILY, &age) == ShareStatus::Ready && age == fixAgeMs);
    assert(location::listWindow(nullptr, 0, 0).receiveStatus == location::ReceiveStatus::Waiting);
    assert(location::preview(OTHER, &age) == ShareStatus::Blocked && age == UINT32_MAX);
    gpsEnabled = false;
    assert(location::preview(FAMILY, &age) == ShareStatus::GpsDisabled && age == UINT32_MAX);
    bind(27, key);
    assert(location::shareAfterText(FAMILY, scope, 27) == ShareStatus::GpsDisabled);
    gpsEnabled = true;
    assert(location::shareAfterText(FAMILY, scope, 28) == ShareStatus::Blocked);
    bind(29, privateFixture(90));
    bind(30, key, OTHER);
    bind(31, key, FAMILY, 42);
    bind(32, key, FAMILY, LOCAL_NODE, 42);
    for (uint32_t id : {29, 30, 31, 32})
        assert(location::shareAfterText(FAMILY, scope, id) == ShareStatus::Blocked);

    bind(40, key);
    haveFix = false;
    assert(location::preview(FAMILY) == ShareStatus::NoFix);
    assert(location::shareAfterText(FAMILY, scope, 40) == ShareStatus::NoFix);
    staleFix = true;
    bind(41, key);
    assert(location::preview(FAMILY) == ShareStatus::Stale);
    assert(location::shareAfterText(FAMILY, scope, 41) == ShareStatus::Stale);
    haveFix = true;
    staleFix = false;
    assert(location::shareAfterText(FAMILY, scope, 41) == ShareStatus::Blocked);
    gpsUtc = 0;
    bind(42, key);
    assert(location::shareAfterText(FAMILY, scope, 42) == ShareStatus::Stale);
    gpsUtc = UTC;

    const auto originalAge = fixAgeMs;
    gpsUtc = UTC + 120;
    fixAgeMs = 120001;
    bind(420, key);
    assert(location::preview(FAMILY, &age) == ShareStatus::Stale && age == 120001);
    assert(location::shareAfterText(FAMILY, scope, 420) == ShareStatus::Stale);
    gpsUtc = UTC;
    fixAgeMs = originalAge;

    bind(43, key);
    router = nullptr;
    assert(location::shareAfterText(FAMILY, scope, 43) == ShareStatus::Blocked);
    router = &radio;
    bind(44, key);
    radio.available = false;
    assert(location::shareAfterText(FAMILY, scope, 44) == ShareStatus::QueueFailed);
    radio.available = true;
    bind(45, key);
    radio.queueResult = ERRNO_NO_INTERFACES;
    assert(location::shareAfterText(FAMILY, scope, 45) == ShareStatus::QueueFailed);
    radio.queueResult = ERRNO_OK;
    bind(46, key);
    radio.beforeEncrypt = [] {
        auto otherPacket = radio.pending;
        CryptoKey key;
        uint8_t hash = 0;
        assert(!location::isPendingPosition(otherPacket));
        assert(!location::encryptionKey(otherPacket, key, hash));
        assert(location::isPendingPosition(radio.pending));
        radio.pending.decoded.want_response = true;
    };
    assert(location::shareAfterText(FAMILY, scope, 46) == ShareStatus::Blocked);
    bind(47, key);
    radio.beforeEncrypt = [] { radio.pending.decoded.payload.bytes[6] ^= 1; };
    assert(location::shareAfterText(FAMILY, scope, 47) == ShareStatus::Blocked && !radio.authorized);
    bind(48, key);
    radio.beforeEncrypt = [] { assert(location::setShareEnabled(false)); };
    assert(location::shareAfterText(FAMILY, scope, 48) == ShareStatus::Blocked && !radio.authorized);
    assert(location::setShareEnabled(true));
    bind(49, key);
    radio.beforeEncrypt = [] { install(FAMILY, "Family", privateFixture(90)); };
    assert(location::shareAfterText(FAMILY, scope, 49) == ShareStatus::Blocked && !radio.authorized);
    radio.beforeEncrypt = nullptr;
    resetChannels(key);
    scope = location::shareScope(FAMILY);
    assert(radio.sent.empty());

    bind(50, key);
    assert(location::shareAfterText(FAMILY, scope + 1, 50) == ShareStatus::Blocked);
    assert(location::shareAfterText(FAMILY, scope, 51) == ShareStatus::Blocked);
    fixAgeMs = 120000;
    gpsUtc = UTC + 120;
    assert(location::preview(FAMILY, &age) == ShareStatus::Ready && age == 120000);
    assert(location::shareAfterText(FAMILY, scope, 50) == ShareStatus::Queued);
    assert(location::shareAfterText(FAMILY, scope, 50) == ShareStatus::Blocked);
    gpsUtc = UTC;
    fixAgeMs = originalAge;
    assert(radio.sent.size() == 1 && radio.authorized);
    const auto packet = radio.sent.front();
    assert(packet.channel == FAMILY && packet.to == NODENUM_BROADCAST && packet.from == LOCAL_NODE);
    assert(packet.priority == meshtastic_MeshPacket_Priority_DEFAULT && location::isFamilyRecord(packet));
    assert(packet.decoded.portnum == meshtastic_PortNum_POSITION_APP && packet.decoded.payload.size > 0);
    assert(!packet.decoded.want_response && !packet.via_mqtt);
    data::Position decoded;
    assert(stock::decode(packet, decoded) == stock::DecodeResult::Timed);
    assert(decoded.latitudeI == gpsFix.latitudeI && decoded.longitudeI == gpsFix.longitudeI && decoded.sampleUtc == UTC);

    uint8_t expectedHash = 'F' ^ 'a' ^ 'm' ^ 'i' ^ 'l' ^ 'y';
    for (int index = 0; index < key.length; ++index)
        expectedHash ^= key.bytes[index];
    assert(radio.appliedHash == expectedHash && radio.appliedKey.length == key.length);
    assert(std::memcmp(radio.appliedKey.bytes, key.bytes, key.length) == 0);
    CryptoKey keyAfterSend;
    uint8_t hashAfterSend = 0;
    assert(!location::encryptionKey(packet, keyAfterSend, hashAfterSend));

    assert(location::transmissionStatus(50) == ShareStatus::Queued);
    location::onRadioResult(50, true); // The text ID is unrelated to actual position TX.
    assert(location::transmissionStatus(50) == ShareStatus::Queued);
    location::onRadioResult(packet.id, true);
    location::onRadioResult(packet.id, false);
    assert(location::transmissionStatus(50) == ShareStatus::Transmitted);

    bind(51, key);
    assert(location::shareAfterText(FAMILY, scope, 51) == ShareStatus::Queued);
    location::onRadioResult(radio.sent.back().id, false);
    assert(location::transmissionStatus(51) == ShareStatus::TxFailed);

    bind(52, key);
    assert(location::shareAfterText(FAMILY, scope, 52) == ShareStatus::Queued);
    timerUs += 119999000;
    assert(location::transmissionStatus(52) == ShareStatus::Queued);
    timerUs += 1000;
    assert(location::transmissionStatus(52) == ShareStatus::TxUnconfirmed);
    location::onRadioResult(radio.sent.back().id, true);
    assert(location::transmissionStatus(52) == ShareStatus::Transmitted);
    timerUs -= 120000000;
    return packet;
}

void tagPeer(meshtastic_MeshPacket &packet, const CryptoKey &key)
{
    constexpr std::size_t bodySize = 17;
    std::array<uint8_t, bodySize + 8> signedBytes{};
    std::copy_n(packet.decoded.payload.bytes, bodySize, signedBytes.begin());
    for (unsigned index = 0; index < 4; ++index) {
        signedBytes[bodySize + index] = static_cast<uint8_t>(packet.from >> (8 * index));
        signedBytes[bodySize + 4 + index] = static_cast<uint8_t>(packet.id >> (8 * index));
    }
    uint8_t digest[32];
    assert(mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key.bytes, key.length, signedBytes.data(),
                           signedBytes.size(), digest) == 0);
    std::copy_n(digest, 16, packet.decoded.payload.bytes + bodySize);
}

std::size_t memberCount()
{
    std::array<location::FamilyMember, data::MAX_LOCATIONS> members{};
    bool ownFresh = false;
    return location::list(members.data(), members.size(), ownFresh);
}

meshtastic_MeshPacket checkReceive(meshtastic_MeshPacket packet, const CryptoKey &key)
{
    data::Payload wire;
    assert(data::encode(gpsFix, wire));
    packet.decoded.portnum = meshtastic_PortNum_PRIVATE_APP;
    packet.decoded.payload.size = 33;
    auto *bytes = packet.decoded.payload.bytes;
    const uint8_t magic[]{'F', 'P', 'L', 1};
    std::copy(std::begin(magic), std::end(magic), bytes);
    std::copy(wire.begin(), wire.end(), bytes + sizeof(magic));
    tagPeer(packet, key);
    location::receive(packet);
    assert(memberCount() == 0);
    packet.from = 42;
    packet.id = 2000;
    location::receive(packet);
    assert(memberCount() == 0); // The sender and packet ID are authenticated.
    tagPeer(packet, key);
    const auto acceptNone = [](const meshtastic_MeshPacket &invalid) {
        location::receive(invalid);
        assert(memberCount() == 0);
    };
    auto invalid = packet;
    invalid.channel = OTHER;
    acceptNone(invalid);
    invalid = packet;
    invalid.via_mqtt = true;
    acceptNone(invalid);
    invalid = packet;
    invalid.pki_encrypted = true;
    acceptNone(invalid);
    invalid = packet;
    invalid.to = LOCAL_NODE;
    acceptNone(invalid);
    invalid = packet;
    invalid.decoded.want_response = true;
    acceptNone(invalid);
    invalid = packet;
    invalid.id++;
    acceptNone(invalid);
    invalid = packet;
    invalid.decoded.payload.bytes[8] ^= 1;
    acceptNone(invalid);
    invalid = packet;
    invalid.decoded.payload.bytes[32] ^= 1;
    acceptNone(invalid);
    invalid = packet;
    invalid.decoded.payload.size--;
    acceptNone(invalid);
    invalid = packet;
    tagPeer(invalid, privateFixture(90));
    acceptNone(invalid);

    assert(location::setShareEnabled(false)); // Receiving does not require transmitting our own position.
    location::receive(packet);
    std::array<location::FamilyMember, data::MAX_LOCATIONS> members{};
    bool ownFresh = false;
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && ownFresh);
    assert(members[0].sender == packet.from && members[0].ageSeconds == 0 && members[0].hasDistance);
    haveFix = false;
    timerUs += 4000000;
    location::receive(packet);
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && !ownFresh);
    assert(members[0].ageSeconds == 4 && !members[0].stale && !members[0].hasDistance);
    haveFix = true;
    assert(location::setShareEnabled(true));
    return packet;
}

void checkStockReceive(meshtastic_MeshPacket packet, const CryptoKey &key)
{
    resetChannels(privateFixture(90));
    resetChannels(key);
    packet.from = 42;
    packet.id = 5000;
    auto other = packet;
    other.channel = OTHER;
    assert(location::isFamilyRecord(packet) && !location::isFamilyRecord(other));
    location::receive(other);
    other = packet;
    other.via_mqtt = true;
    location::receive(other);
    gpsUtc = 0;
    assert(!location::listWindow(nullptr, 0, 0).timeReady);
    location::receive(packet);
    assert(memberCount() == 0);
    const auto pending = location::listWindow(nullptr, 0, 10);
    assert(pending.total == 0 && pending.offset == 0 && pending.count == 0 && !pending.ownFresh);
    assert(location::listWindow(nullptr, 0, 0).receiveStatus == location::ReceiveStatus::TimeRequired);
    gpsUtc = UTC;
    assert(location::listWindow(nullptr, 0, 0).timeReady);
    assert(memberCount() == 1); // The already-received report is usable once trusted UTC returns.
    resetChannels(privateFixture(90));
    resetChannels(key);

    // This is the actual stock Position encoded in checkSend from a two-minute-old fix.
    gpsUtc = UTC + 120;
    location::receive(packet);
    std::array<location::FamilyMember, 1> olderReport{};
    bool localFixFresh = false;
    assert(location::list(olderReport.data(), olderReport.size(), localFixFresh) == 1);
    assert(olderReport[0].sender == packet.from && olderReport[0].reportAgeSeconds == 0 &&
           olderReport[0].ageSeconds == 120);
    timerUs += 4000000;
    assert(location::list(olderReport.data(), olderReport.size(), localFixFresh) == 1 && olderReport[0].ageSeconds == 124);
    timerUs -= 4000000;
    gpsUtc = UTC;
    resetChannels(privateFixture(90));
    resetChannels(key);

    meshtastic_Position phone = meshtastic_Position_init_zero;
    phone.has_latitude_i = phone.has_longitude_i = true;
    phone.latitude_i = 250000;
    phone.longitude_i = 50000;
    phone.location_source = meshtastic_Position_LocSource_LOC_EXTERNAL;
    phone.time = UTC;
    auto encodePhone = [&] {
        auto output = pb_ostream_from_buffer(packet.decoded.payload.bytes, sizeof(packet.decoded.payload.bytes));
        assert(pb_encode(&output, &meshtastic_Position_msg, &phone));
        packet.decoded.payload.size = output.bytes_written;
        ++packet.id;
    };

    phone.timestamp = UTC - 3601;
    encodePhone();
    location::receive(packet);
    assert(memberCount() == 0 && location::listWindow(nullptr, 0, 0).receiveStatus == location::ReceiveStatus::TimestampRejected);
    phone.has_latitude_i = false;
    encodePhone();
    location::receive(packet);
    assert(memberCount() == 0 && location::listWindow(nullptr, 0, 0).receiveStatus == location::ReceiveStatus::MissingFix);
    phone.has_latitude_i = true;

    phone.timestamp = 0;
    packet.to = 43;
    encodePhone();
    location::receive(packet);
    assert(memberCount() == 0); // Another recipient's directed position remains invisible.

    packet.to = LOCAL_NODE;
    encodePhone();
    location::receive(packet);
    std::array<location::FamilyMember, data::MAX_LOCATIONS> members{};
    bool ownFresh = false;
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && ownFresh);
    assert(members[0].ageSeconds == UINT32_MAX && members[0].reportAgeSeconds == 0 && members[0].stale);
    assert(members[0].hasDistance && members[0].distanceMeters > 0);

    phone.timestamp = UTC - 3;
    encodePhone();
    location::receive(packet);
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && ownFresh);
    assert(members[0].sender == packet.from && members[0].ageSeconds == 3 && members[0].hasDistance);
    phone.timestamp = UTC - 8;
    encodePhone();
    location::receive(packet);
    assert(location::list(members.data(), members.size(), ownFresh) == 1);
    assert(members[0].ageSeconds == 3 && members[0].hasDistance);
    phone.timestamp = 0;
    phone.latitude_i += 100000;
    encodePhone();
    location::receive(packet);
    assert(location::list(members.data(), members.size(), ownFresh) == 1);
    assert(members[0].ageSeconds == UINT32_MAX && members[0].hasDistance && members[0].stale);

    const auto lastReportDistance = members[0].distanceMeters;
    const auto lastUntimedPacket = packet;
    phone.timestamp = UTC - 3;
    phone.latitude_i -= 100000;
    encodePhone();
    location::receive(packet);
    timerUs += 600000000;
    // A second copy of this report can outlive the router's finite duplicate history.
    location::receive(lastUntimedPacket);
    assert(location::list(members.data(), members.size(), ownFresh) == 1);
    assert(members[0].ageSeconds == UINT32_MAX && members[0].reportAgeSeconds == 600 && members[0].stale);
    assert(members[0].hasDistance && members[0].distanceMeters == lastReportDistance);
    haveFix = false;
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && !ownFresh);
    assert(members[0].reportAgeSeconds == 600 && !members[0].hasDistance);
    haveFix = true;
    phone.timestamp = UTC;
    encodePhone();
    location::receive(packet);
    location::receive(lastUntimedPacket);
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && members[0].ageSeconds == 0);
    auto newUntimedPacket = lastUntimedPacket;
    newUntimedPacket.id = ++packet.id;
    location::receive(newUntimedPacket);
    assert(location::list(members.data(), members.size(), ownFresh) == 1 && members[0].ageSeconds == UINT32_MAX &&
           members[0].reportAgeSeconds == 0);
    resetChannels(privateFixture(90));
    resetChannels(key);
    assert(memberCount() == 0);
    assert(location::listWindow(nullptr, 0, 0).receiveStatus == location::ReceiveStatus::Waiting);
}

void checkUnsafeChannels(const meshtastic_MeshPacket &peer, const CryptoKey &key)
{
    const auto blocked = [&peer]() {
        assert(location::preview(FAMILY) == ShareStatus::Blocked && location::shareScope(FAMILY) == 0);
        location::receive(peer);
        assert(memberCount() == 0);
    };
    resetChannels(key);
    const auto scope = location::shareScope(FAMILY);
    bind(51, key);
    resetChannels(privateFixture(90));
    assert(location::shareScope(FAMILY) != scope);
    assert(location::shareAfterText(FAMILY, scope, 51) == ShareStatus::Blocked);
    location::receive(peer);
    assert(memberCount() == 0);

    install(FAMILY, "Family", copyKey(defaultpsk));
    blocked();
    auto shortAlias = copyKey(defaultpsk);
    shortAlias.bytes[15] += 42;
    install(FAMILY, "Family", shortAlias);
    blocked();
    install(FAMILY, "Family", copyKey(eventpsk));
    blocked();
    install(FAMILY, "Family", CryptoKey{{7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7}, 16});
    blocked();

    resetChannels(key);
    install(OTHER, "Family", privateFixture(90));
    blocked();
    resetChannels(key);
    install(OTHER, "Other", key);
    blocked();
    resetChannels(key);
    install(OTHER, "Other", CryptoKey{});
    channels.effectiveKeys[OTHER] = key; // Effective inherited/aliased key behind a different raw setting.
    blocked();
    resetChannels(key);
    install(PRIMARY, "Other", key);
    install(FAMILY, "Family", CryptoKey{});
    blocked();

    resetChannels(key);
    channels.slots[FAMILY].settings.uplink_enabled = true;
    blocked();
    assert(location::listWindow(nullptr, 0, 0).receiveStatus == location::ReceiveStatus::Blocked);
    channels.slots[FAMILY].settings.uplink_enabled = false;
    channels.slots[FAMILY].settings.downlink_enabled = true;
    blocked();
    resetChannels(key);
    config.network.enabled_protocols = meshtastic_Config_NetworkConfig_ProtocolFlags_UDP_BROADCAST;
    blocked();
    resetChannels(key);
    owner.is_licensed = true;
    blocked();
    resetChannels(key);
    config.lora.tx_enabled = false;
    assert(location::shareScope(FAMILY) == 0);
    config.lora.tx_enabled = true;
    config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_UNSET;
    assert(location::shareScope(FAMILY) == 0);
}

void checkLocationWindows(meshtastic_MeshPacket packet, const CryptoKey &key)
{
    resetChannels(privateFixture(90));
    resetChannels(key);
    for (size_t i = 0; i < data::MAX_LOCATIONS; ++i) {
        packet.from = 1000 + i;
        ++packet.id;
        tagPeer(packet, key);
        location::receive(packet);
    }
    const auto previousFix = gpsFix;
    gpsFix.longitudeI += 10000;
    std::array<location::FamilyMember, data::MAX_LOCATIONS> full{};
    std::array<location::FamilyMember, 3> visible{};
    bool ownFresh = false;
    assert(location::list(full.data(), full.size(), ownFresh) == full.size() && ownFresh);
    assert(location::list(visible.data(), 2, ownFresh) == 2 && ownFresh && visible[0].sender == full[0].sender &&
           visible[1].sender == full[1].sender);

    const auto check = [&](size_t capacity, size_t requested, size_t expectedOffset) {
        const auto window = location::listWindow(visible.data(), capacity, requested);
        assert(window.total == full.size() && window.count == capacity && window.offset == expectedOffset && window.ownFresh);
        for (size_t i = 0; i < window.count; ++i) {
            const auto &expected = full[expectedOffset + i];
            const auto &member = visible[i];
            assert(member.sender == expected.sender && member.ageSeconds == expected.ageSeconds && member.stale == expected.stale);
            assert(member.hasDistance && expected.hasDistance && member.distanceMeters == expected.distanceMeters);
            assert(std::strcmp(member.direction, expected.direction) == 0 && member.reportAgeSeconds == expected.reportAgeSeconds);
        }
    };
    check(3, 0, 0);
    check(3, 4, 4);
    check(3, SIZE_MAX, full.size() - 3);
    check(2, SIZE_MAX, full.size() - 2);

    install(FAMILY, "Family", privateFixture(91));
    const auto replaced = location::listWindow(visible.data(), 2, SIZE_MAX);
    assert(replaced.total == 0 && replaced.offset == 0 && replaced.count == 0);
    gpsFix = previousFix;
}

void checkHistoryReboot(meshtastic_MeshPacket packet, const CryptoKey &key)
{
    historyEnabled = true;
    resetChannels(privateFixture(99));
    resetChannels(key);
    assert(memberCount() == 0);
    auto untimed = packet;
    packet.from = 88;
    packet.id = 6000;
    gpsUtc = UTC + 60;
    location::receive(packet);
    assert(memberCount() == 1 && historyWrites == 1);
    location::receive(packet);
    assert(historyWrites == 1); // Replays and unrelated channels do not write flash.
    untimed.channel = OTHER;
    location::receive(untimed);
    assert(historyWrites == 1);
    untimed.channel = FAMILY;
    untimed.from = 89;
    untimed.id = 6001;
    meshtastic_Position fix = meshtastic_Position_init_zero;
    fix.has_latitude_i = fix.has_longitude_i = true;
    fix.latitude_i = 100000;
    fix.longitude_i = 200000;
    fix.location_source = meshtastic_Position_LocSource_LOC_EXTERNAL;
    auto stream = pb_ostream_from_buffer(untimed.decoded.payload.bytes, sizeof(untimed.decoded.payload.bytes));
    assert(pb_encode(&stream, &meshtastic_Position_msg, &fix));
    untimed.decoded.payload.size = stream.bytes_written;
    location::receive(untimed);
    assert(memberCount() == 2 && historyWrites == 2 && storedHistory.size() <= 300);

    const auto oldClock = timerUs;
    timerUs = 1000;
    gpsUtc = 0;
    resetChannels(privateFixture(99)); // Another Family key cannot load the saved file.
    assert(memberCount() == 0);
    resetChannels(key); // Recreate the cache from storage with a reset monotonic clock.
    assert(memberCount() == 2 && historyWrites == 2);
    std::array<location::FamilyMember, 2> rows{};
    bool ownFresh = false;
    assert(location::list(rows.data(), rows.size(), ownFresh) == rows.size() && !ownFresh);
    for (const auto &row : rows)
        assert(row.ageSeconds == UINT32_MAX && row.reportAgeSeconds == UINT32_MAX && row.stale);
    assert(rows[0].sender == packet.from && rows[1].sender == untimed.from);

    gpsUtc = UTC + 400;
    assert(location::list(rows.data(), rows.size(), ownFresh) == rows.size());
    assert(rows[0].ageSeconds == 400 && rows[0].stale && rows[0].reportAgeSeconds == UINT32_MAX);
    assert(rows[1].ageSeconds == UINT32_MAX && rows[1].reportAgeSeconds == UINT32_MAX && rows[1].stale);
    location::receive(packet);
    location::receive(untimed);
    assert(historyWrites == 2);
    auto later = packet;
    assert(stock::encode({250000, 50000, UTC + 395}, later));
    ++later.id;
    location::receive(later);
    assert(historyWrites == 3);
    assert(location::list(rows.data(), rows.size(), ownFresh) == rows.size());
    assert(rows[0].ageSeconds == 5 && rows[0].reportAgeSeconds == 0 && !rows[0].stale);

    storedHistory.clear(); // Factory reset removes the files in /prefs.
    resetChannels(privateFixture(99));
    resetChannels(key);
    assert(memberCount() == 0);
    historyEnabled = false;
    gpsUtc = UTC;
    timerUs = oldClock;
}

int main()
{
    const auto key = privateFixture(20);
    resetChannels(key);
    checkPreference();
    checkConsentRevocation(key);
    checkRadioTrackingCapacity(key);
    const auto sent = checkSend(key);
    checkStockReceive(sent, key);
    const auto peer = checkReceive(sent, key);
    checkUnsafeChannels(peer, key);
    checkLocationWindows(peer, key);
    checkHistoryReboot(sent, key);
    std::cout << "Family location send/receive privacy and reboot/rekey history checks passed\n";
}
