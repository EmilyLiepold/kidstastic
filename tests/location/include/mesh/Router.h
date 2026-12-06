#pragma once

#include "mesh/Channels.h"
#include "mesh/MeshTypes.h"
#include <vector>

struct Router {
    bool available = true;
    int queueResult = ERRNO_OK;
    unsigned allocations = 0;
    void (*beforeEncrypt)() = nullptr;
    CryptoKey appliedKey;
    uint8_t appliedHash = 0;
    bool authorized = false;
    meshtastic_MeshPacket pending{};
    std::vector<meshtastic_MeshPacket> sent;

    meshtastic_MeshPacket *allocForSending()
    {
        if (!available)
            return nullptr;
        pending = {};
        pending.from = LOCAL_NODE;
        pending.to = NODENUM_BROADCAST;
        pending.id = 1000 + ++allocations;
        pending.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
        return &pending;
    }

    int sendLocal(meshtastic_MeshPacket *packet, RxSource source);
};

extern Router *router;
