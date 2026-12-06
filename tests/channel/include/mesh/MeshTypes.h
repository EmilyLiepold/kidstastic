#pragma once

#include "mesh/generated/meshtastic/mesh.pb.h"

constexpr uint32_t NODENUM_BROADCAST = UINT32_MAX;
inline bool isFromUs(const meshtastic_MeshPacket *packet) { return packet->from == 0 || packet->from == 99; }
