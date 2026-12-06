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
