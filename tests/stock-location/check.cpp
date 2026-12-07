#include "graphics/PagerFamilyStockPosition.h"

#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <pb_decode.h>
#include <pb_encode.h>

namespace codec = graphics::PagerFamilyStockPosition;
namespace location = graphics::PagerFamilyLocationData;
using codec::DecodeResult;

constexpr uint32_t UTC = 0x65010203;
constexpr location::Position FIX{-1, 0x01020304, UTC};

bool samePosition(const location::Position &a, const location::Position &b)
{
    return a.latitudeI == b.latitudeI && a.longitudeI == b.longitudeI && a.sampleUtc == b.sampleUtc;
}

meshtastic_MeshPacket stockPacket(const meshtastic_Position &position)
{
    meshtastic_MeshPacket packet = meshtastic_MeshPacket_init_zero;
    packet.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    packet.decoded.portnum = meshtastic_PortNum_POSITION_APP;
    auto stream = pb_ostream_from_buffer(packet.decoded.payload.bytes, sizeof(packet.decoded.payload.bytes));
    assert(pb_encode(&stream, &meshtastic_Position_msg, &position));
    packet.decoded.payload.size = stream.bytes_written;
    return packet;
}

void checkEncoding()
{
    meshtastic_MeshPacket packet = meshtastic_MeshPacket_init_zero;
    packet.from = 99;
    packet.to = UINT32_MAX;
    packet.id = 66;
    packet.channel = 2;
    packet.hop_limit = 3;
    packet.priority = meshtastic_MeshPacket_Priority_BACKGROUND;
    packet.which_payload_variant = meshtastic_MeshPacket_encrypted_tag;
    packet.encrypted.size = 1;
    packet.encrypted.bytes[0] = 0x55;
    assert(!codec::encode({900000001, 0, UTC}, packet));
    assert(!codec::encode({0, -1800000001, UTC}, packet));
    assert(!codec::encode({0, 0, 0}, packet));
    assert(packet.which_payload_variant == meshtastic_MeshPacket_encrypted_tag);
    assert(packet.encrypted.size == 1 && packet.encrypted.bytes[0] == 0x55);

    assert(codec::encode(FIX, packet));
    assert(packet.from == 99 && packet.to == UINT32_MAX && packet.id == 66 && packet.channel == 2);
    assert(packet.hop_limit == 3 && packet.priority == meshtastic_MeshPacket_Priority_BACKGROUND);
    assert(packet.which_payload_variant == meshtastic_MeshPacket_decoded_tag);
    assert(packet.decoded.portnum == meshtastic_PortNum_POSITION_APP);
    assert(!packet.decoded.want_response && !packet.decoded.has_bitfield && !packet.decoded.request_id);
    // Independent protobuf wire fixture for the exact signed coordinates, two original timestamps, and precision.
    constexpr std::array<uint8_t, 25> expected{
        0x0d, 0xff, 0xff, 0xff, 0xff,
        0x15, 0x04, 0x03, 0x02, 0x01,
        0x25, 0x03, 0x02, 0x01, 0x65,
        0x28, 0x02,
        0x3d, 0x03, 0x02, 0x01, 0x65,
        0xb8, 0x01, 0x20,
    };
    assert(packet.decoded.payload.size == expected.size());
    assert(std::memcmp(packet.decoded.payload.bytes, expected.data(), expected.size()) == 0);

    meshtastic_Position stock = meshtastic_Position_init_zero;
    auto stream = pb_istream_from_buffer(packet.decoded.payload.bytes, packet.decoded.payload.size);
    assert(pb_decode(&stream, &meshtastic_Position_msg, &stock));
    assert(stock.has_latitude_i && stock.latitude_i == FIX.latitudeI);
    assert(stock.has_longitude_i && stock.longitude_i == FIX.longitudeI);
    assert(stock.time == FIX.sampleUtc && stock.timestamp == FIX.sampleUtc);
    assert(stock.location_source == meshtastic_Position_LocSource_LOC_INTERNAL && stock.precision_bits == 32);
    location::Position restored;
    assert(codec::decode(packet, restored) == DecodeResult::Timed && samePosition(restored, FIX));
}

void checkStockReception()
{
    meshtastic_Position stock = meshtastic_Position_init_zero;
    stock.has_latitude_i = true;
    stock.has_longitude_i = true;
    stock.latitude_i = -900000000;
    stock.longitude_i = 1800000000;
    stock.timestamp = UTC;
    stock.time = UTC + 600;
    stock.location_source = meshtastic_Position_LocSource_LOC_EXTERNAL;
    auto packet = stockPacket(stock);
    packet.rx_time = UTC + 900;
    location::Position decoded;
    assert(codec::decode(packet, decoded) == DecodeResult::Timed);
    assert(samePosition(decoded, {-900000000, 1800000000, UTC}));

    stock.latitude_i = 0;
    stock.longitude_i = 0;
    stock.location_source = meshtastic_Position_LocSource_LOC_INTERNAL;
    assert(codec::decode(stockPacket(stock), decoded) == DecodeResult::Timed && samePosition(decoded, {0, 0, UTC}));

    const auto rejected = [&decoded](const meshtastic_MeshPacket &input) {
        decoded = FIX;
        assert(codec::decode(input, decoded) == DecodeResult::Invalid);
        assert(samePosition(decoded, FIX));
    };
    stock.has_latitude_i = false;
    rejected(stockPacket(stock));
    stock.has_latitude_i = true;
    stock.has_longitude_i = false;
    rejected(stockPacket(stock));
    stock.has_longitude_i = true;
    stock.location_source = meshtastic_Position_LocSource_LOC_MANUAL;
    rejected(stockPacket(stock));
    stock.location_source = meshtastic_Position_LocSource_LOC_UNSET;
    rejected(stockPacket(stock));
    stock.location_source = meshtastic_Position_LocSource_LOC_EXTERNAL;
    auto unknownSource = stockPacket(stock);
    assert(unknownSource.decoded.payload.bytes[15] == 0x28);
    unknownSource.decoded.payload.bytes[16] = 63;
    rejected(unknownSource);
    stock.timestamp = 0;
    stock.latitude_i = 500;
    stock.longitude_i = -500;
    auto timeOnly = stockPacket(stock);
    timeOnly.rx_time = UTC + 900;
    decoded = FIX;
    assert(codec::decode(timeOnly, decoded) == DecodeResult::Untimed && samePosition(decoded, {500, -500, 0}));
    stock.longitude_i = -1800000001;
    rejected(stockPacket(stock));
    stock.longitude_i = -500;
    stock.location_source = meshtastic_Position_LocSource_LOC_MANUAL;
    rejected(stockPacket(stock));
    stock.location_source = meshtastic_Position_LocSource_LOC_EXTERNAL;
    stock.timestamp = 1;
    rejected(stockPacket(stock));
    stock.timestamp = UTC;
    stock.latitude_i = -900000001;
    rejected(stockPacket(stock));
    stock.latitude_i = 0;
    stock.longitude_i = 1800000001;
    rejected(stockPacket(stock));

    auto malformed = packet;
    malformed.which_payload_variant = meshtastic_MeshPacket_encrypted_tag;
    rejected(malformed);
    malformed = packet;
    malformed.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    rejected(malformed);
    malformed = packet;
    malformed.decoded.payload.size = sizeof(malformed.decoded.payload.bytes) + 1;
    rejected(malformed);
    malformed.decoded.payload.size = 0;
    rejected(malformed);
    malformed = packet;
    --malformed.decoded.payload.size;
    rejected(malformed);
}

int main()
{
    checkEncoding();
    checkStockReception();
    std::cout << "Stock Position protobuf precision, sample timestamp, and malformed input checks passed\n";
}
