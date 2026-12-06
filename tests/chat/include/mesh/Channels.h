#pragma once
#include "common.h"

enum meshtastic_Channel_Role { meshtastic_Channel_Role_DISABLED, meshtastic_Channel_Role_PRIMARY, meshtastic_Channel_Role_SECONDARY };
struct meshtastic_ChannelSettings { char name[12] = {}; Key psk; };
struct meshtastic_Channel {
    meshtastic_Channel_Role role = meshtastic_Channel_Role_DISABLED;
    bool has_settings = false;
    meshtastic_ChannelSettings settings;
};
struct Channels {
    meshtastic_Channel slots[8]{};
    uint8_t primary = 0;
    meshtastic_Channel &getByIndex(uint8_t index) { return slots[index]; }
    uint8_t getNumChannels() const { return 8; }
    uint8_t getPrimaryIndex() const { return primary; }
};
extern Channels channels;
constexpr uint8_t defaultpsk[] = {0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59, 0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01};
