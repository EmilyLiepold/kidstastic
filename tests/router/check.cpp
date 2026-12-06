#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>

using ErrorCode = int;
using NodeNum = uint32_t;
using PacketId = uint32_t;
using std::min;
constexpr NodeNum NODENUM_BROADCAST = UINT32_MAX;
constexpr ErrorCode ERRNO_OK = 0;
constexpr ErrorCode ERRNO_UNKNOWN = 32;
constexpr int meshtastic_Routing_Error_NONE = 0;
constexpr int meshtastic_Routing_error_reason_tag = 3;
constexpr int meshtastic_MeshPacket_decoded_tag = 4;
constexpr int meshtastic_MeshPacket_encrypted_tag = 5;
constexpr int meshtastic_PortNum_ROUTING_APP = 5;
constexpr int meshtastic_MeshPacket_TransportMechanism_TRANSPORT_INTERNAL = 0;
constexpr int meshtastic_Routing_Error_MAX_RETRANSMIT = 8;
constexpr int meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA = 1;
constexpr int meshtastic_MeshPacket_TransportMechanism_TRANSPORT_MQTT = 5;
constexpr uint8_t NO_NEXT_HOP_PREFERENCE = 0;

struct meshtastic_MeshPacket {
    NodeNum from = 99;
    NodeNum to = NODENUM_BROADCAST;
    PacketId id = 10;
    uint32_t channel = 4;
    bool want_ack = true;
    bool via_mqtt = false;
    int transport_mechanism = 0;
    uint8_t next_hop = 0;
    int which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    struct Decoded {
        int portnum = 0;
        PacketId request_id = 0;
        struct Payload {
            uint8_t bytes[1]{};
            size_t size = 0;
        } payload;
    } decoded;
};

bool isBroadcast(NodeNum to) { return to == NODENUM_BROADCAST; }
NodeNum getFrom(const meshtastic_MeshPacket *p) { return p->from ? p->from : 99; }
bool isFromUs(const meshtastic_MeshPacket *p) { return getFrom(p) == 99; }
void printPacket(const char *, const meshtastic_MeshPacket *) {}
uint32_t millis() { return 1000; }
#define LOG_DEBUG(...) do {} while (false)
#define LOG_INFO(...) do {} while (false)

#define DEBUG_HEAP_BEFORE do {} while (false)
#define DEBUG_HEAP_AFTER(...) do {} while (false)

struct GlobalPacketId {
    NodeNum node;
    PacketId id;
    explicit GlobalPacketId(const meshtastic_MeshPacket *p) : node(getFrom(p)), id(p->id) {}
    GlobalPacketId(NodeNum node, PacketId id) : node(node), id(id) {}

    bool operator<(const GlobalPacketId &other) const { return node < other.node || (node == other.node && id < other.id); }
};

struct PendingPacket {
    meshtastic_MeshPacket *packet;
    uint32_t nextTxMsec;
    uint8_t numRetransmissions;
    uint32_t familyFingerprint = 0;
};

struct Pool {
    int copies = 0;
    int releases = 0;
    meshtastic_MeshPacket *allocCopy(const meshtastic_MeshPacket &packet)
    {
        ++copies;
        return new meshtastic_MeshPacket(packet);
    }
    void release(meshtastic_MeshPacket *packet)
    {
        ++releases;
        if (packet) {
            --copies;
            delete packet;
        }
    }
} packetPool;

namespace graphics::PagerFamilyChannel {
    uint32_t generation = 15;
    bool enabled = true;
    uint32_t outgoingFingerprint(const meshtastic_MeshPacket &packet)
    {
        return isFromUs(&packet) && isBroadcast(packet.to) && packet.channel == 4 ? generation : 0;
    }
    uint32_t fingerprint() { return generation; }
    bool canSend() { return enabled; }
}

struct Canned {
    std::vector<PacketId> relayed;
    void onFamilyRadioRelay(PacketId id) { relayed.push_back(id); }
} canned;
Canned *cannedMessageModule = &canned;

struct Radio {
    int getPacketTime(const meshtastic_MeshPacket *, bool = false) { return 2; }
};

struct meshtastic_NodeInfoLite { uint8_t next_hop; };
struct NodeDB {
    meshtastic_NodeInfoLite *getMeshNode(NodeNum) { return nullptr; }
    NodeNum getNodeNum() const { return 99; }
} db;
NodeDB *nodeDB = &db;

struct FloodingRouter {
    int attempts = 0;
    ErrorCode queueStatus = ERRNO_OK;
    ErrorCode send(meshtastic_MeshPacket *p)
    {
        ++attempts;
        packetPool.release(p);
        return queueStatus;
    }
    bool shouldFilterReceived(const meshtastic_MeshPacket *) { return false; }
};

struct NextHopRouter : FloodingRouter {
    std::map<GlobalPacketId, PendingPacket> pending;
    std::vector<int> acks;
    std::vector<PacketId> canceled;
    Radio radio;
    Radio *iface = &radio;
    static constexpr uint8_t NUM_RELIABLE_RETX = 3;
    static NodeNum getNodeNum() { return 99; }

    PendingPacket *startRetransmission(meshtastic_MeshPacket *packet, uint8_t tries)
    {
        const GlobalPacketId key(packet);
        stopRetransmission(key);
        return &pending.emplace(key, PendingPacket{packet, millis(), static_cast<uint8_t>(tries - 1)}).first->second;
    }
    PendingPacket *findPendingPacket(GlobalPacketId key)
    {
        const auto it = pending.find(key);
        return it == pending.end() ? nullptr : &it->second;
    }
    bool stopRetransmission(GlobalPacketId key)
    {
        auto it = pending.find(key);
        if (it == pending.end())
            return false;
        packetPool.release(it->second.packet);
        pending.erase(it);
        return true;
    }
    void cancelSending(NodeNum, PacketId id) { canceled.push_back(id); }
    void sendAckNak(int error, NodeNum, PacketId, uint32_t) { acks.push_back(error); }
    void setNextTx(PendingPacket *entry) { entry->nextTxMsec = millis() + 100; }
    ErrorCode send(meshtastic_MeshPacket *p) { return FloodingRouter::send(p); }
    bool shouldFilterReceived(const meshtastic_MeshPacket *p) { return FloodingRouter::shouldFilterReceived(p); }
    int32_t doRetransmissions();
};

struct ReliableRouter : NextHopRouter {
    ErrorCode send(meshtastic_MeshPacket *p);
    bool shouldFilterReceived(const meshtastic_MeshPacket *p);
    void submit(PacketId id, int channel = 4)
    {
        meshtastic_MeshPacket p{};
        p.id = id;
        p.channel = channel;
        assert(send(packetPool.allocCopy(p)) == queueStatus);
    }
    void echo(PacketId id, int transport)
    {
        meshtastic_MeshPacket p{};
        p.id = id;
        p.transport_mechanism = transport;
        shouldFilterReceived(&p);
    }
};

enum class ProcessMessage { CONTINUE };
struct meshtastic_Routing {
    int which_variant = 0;
    int error_reason = meshtastic_Routing_Error_NONE;
};
constexpr meshtastic_Routing meshtastic_Routing_init_default{};
constexpr int meshtastic_Routing_fields = 0;
bool pb_decode_from_bytes(const uint8_t *bytes, size_t size, int, meshtastic_Routing *routing)
{
    if (size != 1)
        return false;
    routing->which_variant = meshtastic_Routing_error_reason_tag;
    routing->error_reason = bytes[0];
    return true;
}
namespace graphics::PagerFamilyUI {
    std::vector<PacketId> rejected;
    void onDelivery(PacketId id, bool relayed)
    {
        assert(!relayed);
        rejected.push_back(id);
    }
}
struct PacketInterest {
    virtual ~PacketInterest() = default;
    virtual bool wantPacket(const meshtastic_MeshPacket *) = 0;
};
struct CannedMessageModule { ProcessMessage handleReceived(const meshtastic_MeshPacket &); };

enum RxSource { RX_SRC_LOCAL, RX_SRC_USER, RX_SRC_RADIO };

namespace graphics::PagerFamilyLocation {
    constexpr int PRIVATE_APP = 256;
    constexpr int POSITION_APP = 3;
    std::vector<PacketId> accepted;

    bool isFamilyRecord(const meshtastic_MeshPacket &packet)
    {
        return packet.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
               (packet.decoded.portnum == PRIVATE_APP || (packet.decoded.portnum == POSITION_APP && packet.channel == 4));
    }

    void receive(const meshtastic_MeshPacket &packet)
    {
        assert(isFamilyRecord(packet));
        accepted.push_back(packet.id);
    }
}

struct ReceiveGate {
    int genericCalls = 0;
    std::vector<PacketId> relayed;

    void sniffReceived(const meshtastic_MeshPacket *packet, const meshtastic_MeshPacket *decoded)
    {
        assert(packet && packet->which_payload_variant == meshtastic_MeshPacket_encrypted_tag);
        assert(!decoded);
        relayed.push_back(packet->id);
    }

    void handle(meshtastic_MeshPacket *p, RxSource src, meshtastic_MeshPacket *p_encrypted, bool skipHandle);
};

#include "selected-methods.inc"

void checkLocationReceiveGate()
{
    using namespace graphics::PagerFamilyLocation;
    struct Case {
        RxSource source = RX_SRC_RADIO;
        int transport = meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA;
        bool viaMqtt = false;
        int originalVariant = meshtastic_MeshPacket_encrypted_tag;
        bool skip = false;
        int port = PRIVATE_APP;
        uint32_t channel = 4;
    };
    constexpr Case cases[]{
        {},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA, false,
         meshtastic_MeshPacket_encrypted_tag, false, POSITION_APP},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA, true},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_MQTT},
        {RX_SRC_USER},
        {RX_SRC_LOCAL},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA, false, 0},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA, false, meshtastic_MeshPacket_decoded_tag},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA, false, meshtastic_MeshPacket_encrypted_tag, true},
        {RX_SRC_RADIO, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA, false,
         meshtastic_MeshPacket_encrypted_tag, false, POSITION_APP, 0},
    };
    ReceiveGate gate;
    PacketId id = 40;
    for (const auto &test : cases) {
        meshtastic_MeshPacket packet;
        packet.from = 42;
        packet.id = id++;
        packet.via_mqtt = test.viaMqtt;
        packet.transport_mechanism = test.transport;
        packet.channel = test.channel;
        packet.decoded.portnum = test.port;
        meshtastic_MeshPacket original = packet;
        original.which_payload_variant = test.originalVariant;
        const int releases = packetPool.releases;
        auto *copy = test.originalVariant ? packetPool.allocCopy(original) : nullptr;
        gate.handle(&packet, test.source, copy, test.skip);
        assert(packetPool.copies == 0 && packetPool.releases == releases + 1);
        const auto expectedAccepted = packet.id == 40 ? std::vector<PacketId>{40} : std::vector<PacketId>{40, 41};
        assert(accepted == expectedAccepted && gate.relayed == accepted);
        assert(gate.genericCalls == (test.channel == 4 ? 0 : 1));
    }
}

int main()
{
    ReliableRouter router;
    router.queueStatus = ERRNO_UNKNOWN;
    router.submit(1);
    assert(router.pending.empty() && packetPool.copies == 0);
    const int failedAttempts = router.attempts;
    router.doRetransmissions();
    assert(router.attempts == failedAttempts);

    router.queueStatus = ERRNO_OK;
    router.submit(2);
    router.submit(3);
    assert(router.pending.size() == 2);
    router.echo(3, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_MQTT);
    assert(router.pending.size() == 2 && canned.relayed.empty() && router.acks.empty());
    router.echo(3, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA);
    assert(router.pending.size() == 1 && canned.relayed == std::vector<PacketId>{3} && router.acks.size() == 1);
    router.echo(2, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA);
    assert(router.pending.empty() && (canned.relayed == std::vector<PacketId>{3, 2}));

    router.submit(4);
    const int attemptsBeforeRekey = router.attempts;
    ++graphics::PagerFamilyChannel::generation;
    router.doRetransmissions();
    assert(router.pending.empty() && router.attempts == attemptsBeforeRekey && router.canceled.back() == 4);

    router.submit(5);
    graphics::PagerFamilyChannel::enabled = false;
    router.doRetransmissions();
    assert(router.pending.empty() && router.canceled.back() == 5);

    // An ordinary channel preserves the stock retry and synthetic echo behavior.
    router.queueStatus = ERRNO_UNKNOWN;
    router.submit(6, 0);
    assert(router.pending.size() == 1);
    router.echo(6, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_MQTT);
    assert(router.pending.size() == 1 && router.acks.size() == 3);
    router.echo(6, meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA);
    assert(router.pending.empty() && canned.relayed.size() == 2 && packetPool.copies == 0);
    // The module dispatcher uses wantPacket before handleReceived.
    CannedInterest interest;
    CannedMessageModule handler;
    meshtastic_MeshPacket notice{};
    notice.to = 99;
    notice.decoded.portnum = meshtastic_PortNum_ROUTING_APP;
    notice.decoded.request_id = 17;
    notice.decoded.payload.size = 1;
    notice.decoded.payload.bytes[0] = meshtastic_Routing_Error_MAX_RETRANSMIT;
    assert(interest.wantPacket(&notice));
    handler.handleReceived(notice);
    assert(graphics::PagerFamilyUI::rejected == std::vector<PacketId>{17});
    notice.decoded.request_id = 18;
    notice.decoded.payload.bytes[0] = meshtastic_Routing_Error_NONE;
    handler.handleReceived(notice);
    notice.decoded.payload.bytes[0] = meshtastic_Routing_Error_MAX_RETRANSMIT;
    notice.transport_mechanism = meshtastic_MeshPacket_TransportMechanism_TRANSPORT_MQTT;
    handler.handleReceived(notice);
    assert(graphics::PagerFamilyUI::rejected == std::vector<PacketId>{17});
    notice.which_payload_variant = 0;
    assert(!interest.wantPacket(&notice));
    checkLocationReceiveGate();
    std::puts("Radio path checks passed for queue rejection, MQTT echo, out-of-order relays, channel rekey, and local NAK dispatch");
    std::puts("Private location gate consumed only remote LoRa records with ciphertext and kept ordinary module dispatch");
}
