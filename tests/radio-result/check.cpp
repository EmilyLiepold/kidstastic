#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <utility>
#include <vector>

#define LOG_DEBUG(...) ((void)0)
#define LOG_WARN(...) ((void)0)
#define LOG_ERROR(...) ((void)0)
#define RECORD_CRITICALERROR(...) ((void)0)

constexpr uint32_t LOCAL_NODE = 99;
constexpr uint32_t NODENUM_BROADCAST_NO_LORA = 1;
constexpr int meshtastic_Config_LoRaConfig_RegionCode_UNSET = 0;
constexpr int meshtastic_PowerMon_State_Lora_TXOn = 1;
constexpr int RADIOLIB_ERR_NONE = 0;
constexpr int RADIOLIB_IRQ_TX_DONE = 2;
constexpr int RADIOLIB_IRQ_TIMEOUT = 3;
constexpr int TX_LOG = 0;
constexpr int ERRNO_OK = 0;
constexpr int ERRNO_DISABLED = 1;
constexpr int ERRNO_UNKNOWN = 2;
constexpr int ERRNO_SHOULD_RELEASE = 3;

using ErrorCode = int;
using NodeNum = uint32_t;
using PacketId = uint32_t;

struct meshtastic_MeshPacket {
    NodeNum from = LOCAL_NODE;
    uint32_t to = UINT32_MAX;
    PacketId id = 293;
};

bool isFromUs(const meshtastic_MeshPacket *packet) { return packet->from == 0 || packet->from == LOCAL_NODE; }
uint32_t millis() { return 7; }
void printPacket(const char *, meshtastic_MeshPacket *) {}

using Result = std::pair<uint32_t, bool>;
std::vector<Result> results;
namespace graphics::PagerFamilyLocation
{
void onRadioResult(uint32_t id, bool transmitted) { results.emplace_back(id, transmitted); }
} // namespace graphics::PagerFamilyLocation

struct Config {
    struct {
        int region = 1;
        bool tx_enabled = true;
    } lora;
} config;

struct Queue {
    meshtastic_MeshPacket *packet = nullptr;
    bool accepts = true;

    bool enqueue(meshtastic_MeshPacket *incoming, bool *dropped)
    {
        *dropped = false;
        if (!accepts || packet)
            return false;
        packet = incoming;
        return true;
    }

    meshtastic_MeshPacket *remove(NodeNum from, PacketId id)
    {
        return packet && packet->from == from && packet->id == id ? std::exchange(packet, nullptr) : nullptr;
    }
};

struct {
    unsigned released = 0;
    void release(meshtastic_MeshPacket *) { ++released; }
} packetPool;

struct {
    void clearState(int) {}
} fakePower, *powerMon = &fakePower;

struct {
    void logAirtime(int, uint32_t) {}
} fakeAirtime, *airTime = &fakeAirtime;

struct Driver {
    int startResult = RADIOLIB_ERR_NONE;
    int txDone = 0;
    int txTimeout = 0;
    unsigned irqReads = 0;

    int startTransmit(uint8_t *, std::size_t) { return startResult; }
    int checkIrq(int irq)
    {
        assert(irq == RADIOLIB_IRQ_TX_DONE || irq == RADIOLIB_IRQ_TIMEOUT);
        ++irqReads;
        return irq == RADIOLIB_IRQ_TX_DONE ? txDone : txTimeout;
    }
};

struct RadioLibInterface {
    bool disabled = false;
    Queue txQueue;
    Driver driver;
    Driver *iface = &driver;
    meshtastic_MeshPacket *sendingPacket = nullptr;
    uint8_t radioBuffer = 0;
    uint32_t lastTxStart = 0;
    unsigned txDrop = 0, txGood = 0, txRelay = 0, received = 0;

    void setTransmitDelay() {}
    void configHardwareForSend() {}
    void enableInterrupt(void (*)()) {}
    static void isrTxLevel0() {}
    uint32_t getPacketTime(const meshtastic_MeshPacket *) { return 23; }
    void startReceive() { ++received; }

    std::size_t beginSending(meshtastic_MeshPacket *packet)
    {
        assert(!sendingPacket);
        sendingPacket = packet;
        return 8;
    }

    ErrorCode send(meshtastic_MeshPacket *packet);
    bool cancelSending(NodeNum from, PacketId id);
    void handleTransmitInterrupt();
    enum class TxResult { Failed, Sent, Unconfirmed };
    void completeSending(TxResult result = TxResult::Failed);
    bool startSend(meshtastic_MeshPacket *packet);
};

#include "radio-methods.inc"

void checkIrqAndAbort()
{
    RadioLibInterface radio;
    meshtastic_MeshPacket packet;
    assert(radio.send(&packet) == ERRNO_OK && results.empty());
    assert(radio.startSend(radio.txQueue.remove(packet.from, packet.id)) && results.empty());
    radio.driver.txDone = 1;
    radio.handleTransmitInterrupt();
    assert((results == std::vector<Result>{{packet.id, true}}));
    assert(!radio.sendingPacket && radio.driver.irqReads == 1);
    radio.handleTransmitInterrupt();
    assert(results.size() == 1 && radio.driver.irqReads == 1);

    results.clear();
    assert(radio.startSend(&packet));
    radio.driver.txDone = 0;
    radio.driver.txTimeout = 1;
    radio.handleTransmitInterrupt();
    assert((results == std::vector<Result>{{packet.id, false}}));

    for (const auto &[done, timeout] : {std::pair{0, 0}, std::pair{0, -1}, std::pair{-1, 1}}) {
        results.clear();
        assert(radio.startSend(&packet));
        radio.driver.txDone = done;
        radio.driver.txTimeout = timeout;
        radio.handleTransmitInterrupt();
        assert(results.empty() && !radio.sendingPacket);
    }

    results.clear();
    assert(radio.startSend(&packet));
    radio.completeSending(); // Forced standby is not TX_DONE.
    assert((results == std::vector<Result>{{packet.id, false}}));
    radio.handleTransmitInterrupt();
    assert(results.size() == 1);

    results.clear();
    radio.driver.startResult = -1;
    assert(!radio.startSend(&packet));
    assert(!radio.sendingPacket && radio.received == 1);
    assert((results == std::vector<Result>{{packet.id, false}}));
}

void checkDropsAndOtherSenders()
{
    RadioLibInterface radio;
    meshtastic_MeshPacket packet;
    results.clear();
    assert(radio.send(&packet) == ERRNO_OK && results.empty());
    assert(!radio.cancelSending(packet.from, packet.id + 1) && results.empty());
    assert(radio.cancelSending(packet.from, packet.id));
    assert((results == std::vector<Result>{{packet.id, false}}));

    results.clear();
    radio.txQueue.accepts = false;
    assert(radio.send(&packet) == ERRNO_UNKNOWN);
    assert((results == std::vector<Result>{{packet.id, false}}));

    results.clear();
    config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_UNSET;
    assert(radio.send(&packet) == ERRNO_DISABLED);
    assert((results == std::vector<Result>{{packet.id, false}}));
    config.lora.region = 1;

    results.clear();
    radio.disabled = true;
    assert(!radio.startSend(&packet));
    assert((results == std::vector<Result>{{packet.id, false}}));

    results.clear();
    radio.disabled = false;
    radio.driver.txDone = 1;
    for (const auto origin : {0U, 123U}) {
        packet.from = origin;
        assert(radio.startSend(&packet));
        radio.handleTransmitInterrupt();
        assert(results.empty());
    }
    packet.from = LOCAL_NODE;
    packet.id = 0;
    assert(radio.startSend(&packet));
    radio.handleTransmitInterrupt();
    assert(results.empty());
}

int main()
{
    checkIrqAndAbort();
    checkDropsAndOtherSenders();
    std::cout << "Radio transmit result, timeout, abort and queue rejection checks passed\n";
}
