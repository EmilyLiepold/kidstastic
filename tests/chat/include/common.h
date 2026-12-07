#pragma once
#include <cstdint>
#include <cstring>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

constexpr uint32_t NODENUM_BROADCAST = 0xffffffff;
constexpr unsigned char INPUT_BROKER_MSG_EMOTE_LIST = 0x8f;
using ChannelIndex = uint8_t;
enum input_broker_event {
    INPUT_BROKER_NONE = 0,
    INPUT_BROKER_SELECT = 10,
    INPUT_BROKER_SELECT_LONG = 11,
    INPUT_BROKER_UP_LONG = 12,
    INPUT_BROKER_DOWN_LONG = 13,
    INPUT_BROKER_UP = 17,
    INPUT_BROKER_DOWN = 18,
    INPUT_BROKER_LEFT = 19,
    INPUT_BROKER_RIGHT = 20,
    INPUT_BROKER_CANCEL = 24,
    INPUT_BROKER_BACK = 27,
    INPUT_BROKER_USER_PRESS,
    INPUT_BROKER_ALT_PRESS,
    INPUT_BROKER_ALT_LONG,
    INPUT_BROKER_ANYKEY = 0xff,
};
struct InputEvent {
    const char *source;
    input_broker_event inputEvent;
    unsigned char kbchar;
    uint16_t touchX;
    uint16_t touchY;
    uint32_t physicalPressId = 0;
};
struct Key { size_t size = 0; uint8_t bytes[32] = {}; };
struct User { Key public_key; bool is_unmessagable=false; char long_name[40]={}; char short_name[5]={}; };
struct meshtastic_NodeInfoLite {
    uint32_t num=0; bool is_favorite=false; bool is_ignored=false; bool has_user=true; User user;
};
struct NodeDB {
    std::vector<meshtastic_NodeInfoLite> nodes;
    uint32_t getNodeNum() const { return 99; }
    const meshtastic_NodeInfoLite *readNextMeshNode(uint32_t &index) const {
        return index < nodes.size() ? &nodes[index++] : nullptr;
    }
    const meshtastic_NodeInfoLite *getMeshNode(uint32_t id) const {
        for (const auto &node : nodes)
            if (node.num == id)
                return &node;
        return nullptr;
    }
};
extern NodeDB *nodeDB;
constexpr int meshtastic_MeshPacket_decoded_tag = 4;
constexpr int meshtastic_PortNum_TEXT_MESSAGE_APP = 1;
constexpr int meshtastic_Config_LoRaConfig_RegionCode_UNSET = 0;
struct PacketData { int portnum=1; struct { size_t size = 0; uint8_t bytes[237]={}; } payload; };
struct _meshtastic_MeshPacket { uint32_t from=1; uint32_t to=NODENUM_BROADCAST; bool pki_encrypted=false; uint32_t id=89;
    ChannelIndex channel=2;
    int which_payload_variant=meshtastic_MeshPacket_decoded_tag; PacketData decoded; };
using meshtastic_MeshPacket = _meshtastic_MeshPacket;
struct Security { Key private_key; };
struct Radio { bool tx_enabled=true; int region=1; };
struct FakeConfig { Security security; Radio lora; };
struct FakeOwner { bool is_licensed=false; };
extern FakeConfig config;
extern FakeOwner owner;
extern uint32_t nowMs;
inline uint32_t millis() { return nowMs; }
struct Throttle { static bool isWithinTimespanMs(uint32_t start,uint32_t interval) { return millis()-start<interval; } };
namespace concurrency {
using Lock = std::mutex;
using LockGuard = std::lock_guard<Lock>;
}
#include "mock-display.h"
namespace graphics {
struct Screen {
    void runNow() { ++wakeRequests; }
    void setFastFramerate() {}
    bool isOverlayBannerShowing() const { return overlayShowing; }
    bool isFamilyFrameActive() const { return familyFrameActive; }
    int wakeRequests = 0;
    bool overlayShowing = false;
    bool familyFrameActive = true;
};
}
extern graphics::Screen *screen;
struct PowerStatus {
    bool hasBattery = true;
    uint8_t batteryPercent = 78;
    bool charging = false;

    bool getHasBattery() const { return hasBattery; }
    uint8_t getBatteryChargePercent() const { return batteryPercent; }
    bool getIsCharging() const { return charging; }
};
extern PowerStatus *powerStatus;
enum class MessageType { DM_TO_US, BROADCAST };
struct StoredMessage {
    MessageType type=MessageType::DM_TO_US;
    uint32_t sender=99,dest=1,familyPacketId=0;
    size_t textLength=0;
    std::string text;
};
struct MessageStore {
    std::deque<StoredMessage> messages;
    const auto &getMessages() const { return messages; }
    static const char *getText(const StoredMessage &message) { return message.text.c_str(); }
};
extern MessageStore messageStore;
struct CannedMessageModule {
    const char *presets="I'm here|On my way|Please come get me";
    std::vector<std::string> sent;
    uint32_t dest=0;
    ChannelIndex channel=0;
    const char *getFamilyPresets() const { return presets; }
    bool failSend = false;
    uint32_t sendFamilyText(uint32_t to, ChannelIndex slot, const char *text) {
        if (failSend) return 0;
        dest=to;
        channel=slot;
        sent.emplace_back(text);
        StoredMessage message;
        message.dest=to;
        message.familyPacketId=static_cast<uint32_t>(90 + sent.size());
        message.text=text;
        message.textLength=message.text.size();
        messageStore.messages.push_back(message);
        return message.familyPacketId;
    }
};
extern CannedMessageModule *cannedMessageModule;
