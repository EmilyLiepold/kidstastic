#pragma once

#include "configuration.h"
#include <array>

using ChannelIndex = uint8_t;

struct CryptoKey {
    uint8_t bytes[32]{};
    int8_t length = 0;
};

struct Channels {
    std::array<meshtastic_Channel, 8> slots{};
    std::array<CryptoKey, 8> effectiveKeys{};
    ChannelIndex primary = 0;

    meshtastic_Channel &getByIndex(ChannelIndex index) { return slots.at(index); }
    ChannelIndex getPrimaryIndex() const { return primary; }
    ChannelIndex getNumChannels() const { return slots.size(); }
    CryptoKey getKey(ChannelIndex index, bool = false) const { return effectiveKeys.at(index); }
};

extern Channels channels;
constexpr uint8_t defaultpsk[] = {0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
                                  0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01};
constexpr uint8_t eventpsk[] = {0x38, 0x4b, 0xbc, 0xc0, 0x1d, 0xc0, 0x22, 0xd1, 0x81, 0xbf, 0x36,
                               0xb8, 0x61, 0x21, 0xe1, 0xfb, 0x96, 0xb7, 0x2e, 0x55, 0xbf, 0x74,
                               0x22, 0x7e, 0x9d, 0x6a, 0xfb, 0x48, 0xd6, 0x4c, 0xb1, 0xa1};
