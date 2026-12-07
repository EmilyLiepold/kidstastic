#pragma once

#include "configuration.h"

constexpr uint32_t NODENUM_BROADCAST = UINT32_MAX;
constexpr uint32_t LOCAL_NODE = 99;
constexpr int ERRNO_OK = 0;
constexpr int ERRNO_NO_INTERFACES = 33;

enum RxSource { RX_SRC_LOCAL, RX_SRC_RADIO, RX_SRC_USER };

inline bool isFromUs(const meshtastic_MeshPacket *packet) { return packet->from == 0 || packet->from == LOCAL_NODE; }
inline bool isToUs(const meshtastic_MeshPacket *packet) { return packet->to == LOCAL_NODE; }

struct PacketPool {
    int released = 0;
    void release(meshtastic_MeshPacket *) { ++released; }
};

extern PacketPool packetPool;
