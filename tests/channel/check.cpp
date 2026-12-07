#include "graphics/PagerFamilyChannel.h"
#include "mesh/Channels.h"
#include "mesh/MeshTypes.h"
#include <cassert>
#include <cstdio>
#include <cstring>

Channels channels;
meshtastic_User owner{};
meshtastic_LocalConfig config{};

using namespace graphics::PagerFamilyChannel;

meshtastic_Channel &setChannel(ChannelIndex slot, const char *name, meshtastic_Channel_Role role, pb_size_t keySize)
{
    auto &channel = channels.slots[slot];
    channel = {};
    channel.index = slot;
    channel.role = role;
    channel.has_settings = true;
    std::strcpy(channel.settings.name, name);
    channel.settings.psk.size = keySize;
    for (pb_size_t i = 0; i < keySize; ++i)
        channel.settings.psk.bytes[i] = static_cast<uint8_t>(i + slot + 2);
    return channel;
}

int main()
{
    config.lora.tx_enabled = true;
    config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_US;
    auto &primary = setChannel(0, "MediumFast", meshtastic_Channel_Role_PRIMARY, 1);
    uint32_t unavailable = 1;
    assert(find(unavailable) == -1 && unavailable == 0);
    assert(find() == -1 && !canSend() && fingerprint() == 0);

    auto &family = setChannel(4, "Family", meshtastic_Channel_Role_SECONDARY, 32);
    assert(find() == 4 && canSend());
    std::array<uint8_t, 32> historyKey{};
    std::size_t keyLength = 0;
    assert(copyHistoryKey(historyKey, keyLength) && keyLength == 32 &&
           std::memcmp(historyKey.data(), family.settings.psk.bytes, keyLength) == 0);
    auto privatePsk = family.settings.psk;
    std::memcpy(family.settings.psk.bytes, eventpsk, sizeof(eventpsk));
    assert(!copyHistoryKey(historyKey, keyLength) && keyLength == 0);
    family.settings.psk = privatePsk;
    uint32_t familyFingerprint;
    assert(find(familyFingerprint) == 4);
    assert(familyFingerprint != 0 && fingerprint() == familyFingerprint);

    auto packet = meshtastic_MeshPacket{};
    packet.from = 42;
    packet.to = NODENUM_BROADCAST;
    packet.channel = 4;
    packet.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    packet.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    assert(matches(packet));
    assert(outgoingFingerprint(packet) == 0);
    packet.from = 99;
    assert(!matches(packet) && outgoingFingerprint(packet) == familyFingerprint);
    packet.from = 0;
    assert(!matches(packet) && outgoingFingerprint(packet) == familyFingerprint);
    packet.channel = 0;
    assert(outgoingFingerprint(packet) == 0);
    packet.from = 42;
    packet.channel = 0;
    assert(!matches(packet));
    packet.channel = 4;
    packet.to = 99;
    assert(!matches(packet));
    packet.to = NODENUM_BROADCAST;
    packet.from = 0;
    assert(!matches(packet));
    packet.from = 99;
    assert(!matches(packet));
    packet.from = 42;
    packet.pki_encrypted = true;
    assert(!matches(packet));
    packet.pki_encrypted = false;
    packet.decoded.portnum = meshtastic_PortNum_NODEINFO_APP;
    assert(!matches(packet));
    packet.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    packet.which_payload_variant = meshtastic_MeshPacket_encrypted_tag;
    assert(!matches(packet));

    family.settings.psk.bytes[15] ^= 0x80;
    const auto rekeyedFingerprint = fingerprint();
    assert(rekeyedFingerprint != familyFingerprint);
    packet.from = 99;
    packet.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    assert(outgoingFingerprint(packet) == rekeyedFingerprint);
    family.settings.psk.bytes[15] ^= 0x80;
    assert(fingerprint() != familyFingerprint && fingerprint() != rekeyedFingerprint);
    setChannel(6, "Family", meshtastic_Channel_Role_SECONDARY, 32);
    assert(find() == -1 && !canSend());
    channels.slots[6].role = meshtastic_Channel_Role_DISABLED;
    assert(find() == 4);
    std::strcpy(family.settings.name, "family");
    assert(find() == -1);
    std::strcpy(family.settings.name, "Family");
    family.has_settings = false;
    assert(find() == -1);
    family.has_settings = true;

    family.settings.psk.size = 1;
    assert(find() == -1);
    family.settings.psk.size = 16;
    std::memcpy(family.settings.psk.bytes, defaultpsk, sizeof(defaultpsk));
    family.settings.psk.bytes[15] = 5;
    assert(find() == -1);
    family.settings.psk = {};
    assert(find() == -1);
    setChannel(0, "MediumFast", meshtastic_Channel_Role_PRIMARY, 16);
    assert(find() == 4);
    const auto inheritedFingerprint = fingerprint();
    primary.settings.psk.bytes[0] ^= 0x80;
    assert(fingerprint() != inheritedFingerprint);
    family.settings.psk.size = 32;
    assert(find() == -1);

    family.role = meshtastic_Channel_Role_DISABLED;
    std::strcpy(primary.settings.name, "Family");
    assert(find() == 0 && canSend());
    config.lora.tx_enabled = false;
    assert(find() == 0 && !canSend());
    config.lora.tx_enabled = true;
    config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_UNSET;
    assert(find() == 0 && !canSend());
    config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_US;
    owner.is_licensed = true;
    assert(find() == -1 && !canSend());
    std::puts("Family channel selection and receive tests passed");
}
