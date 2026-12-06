#pragma once
#include "common.h"
inline bool isFromUs(const meshtastic_MeshPacket *packet) { return packet->from == 0 || packet->from == nodeDB->getNodeNum(); }
