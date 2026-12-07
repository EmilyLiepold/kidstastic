#pragma once

#include "mesh/generated/meshtastic/mesh.pb.h"
#include "mesh/generated/meshtastic/localonly.pb.h"


using ChannelIndex = uint8_t;

class Channels
{
  public:
    meshtastic_Channel slots[8]{};
    ChannelIndex primary = 0;

    meshtastic_Channel &getByIndex(ChannelIndex index) { return slots[index]; }
    ChannelIndex getNumChannels() { return 8; }
    ChannelIndex getPrimaryIndex() const { return primary; }
};

extern Channels channels;
extern meshtastic_User owner;
extern meshtastic_LocalConfig config;

static const uint8_t defaultpsk[] = {0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
                                     0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01};

static const uint8_t eventpsk[] = {0x38, 0x4b, 0xbc, 0xc0, 0x1d, 0xc0, 0x22, 0xd1, 0x81, 0xbf, 0x36,
                                   0xb8, 0x61, 0x21, 0xe1, 0xfb, 0x96, 0xb7, 0x2e, 0x55, 0xbf, 0x74,
                                   0x22, 0x7e, 0x9d, 0x6a, 0xfb, 0x48, 0xd6, 0x4c, 0xb1, 0xa1};
