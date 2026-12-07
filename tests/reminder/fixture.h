#pragma once
#include "graphics/PagerFamilyAlerts.h"
#include "graphics/PagerFamilyReminder.h"
#include <algorithm>
#include <cassert>
#include <iostream>

namespace reminder = graphics::PagerFamilyReminder;
namespace alerts = graphics::PagerFamilyAlerts;

constexpr int32_t EXT_NOTIFICATION_FAST_THREAD_MS = 25;
constexpr uint32_t REPEAT_MS = 120000;

uint32_t now = 0;
uint32_t scope = 17;
alerts::Mode mode = alerts::Mode::Vibrate;

uint32_t millis() { return now; }
alerts::Mode alerts::getMode() { return mode; }

struct _meshtastic_MeshPacket {
    uint32_t from = 100;
    uint32_t id = 1;
    int channel = 2;
    bool text = true;
};
using meshtastic_MeshPacket = _meshtastic_MeshPacket;

namespace graphics::PagerFamilyChannel
{
uint32_t fingerprint() { return scope; }
int find(uint32_t &generation) { generation = scope; return scope ? 2 : -1; }
int find() { return scope ? 2 : -1; }
bool matches(const meshtastic_MeshPacket &packet)
{
    return packet.text && find() >= 0 && packet.channel == find() && packet.from != 55 && packet.from != 0;
}
}

struct Channels {
    struct Channel {
        struct Settings {
            bool has_module_settings = true;
            struct ModuleSettings {
                bool is_muted = false;
            } module_settings;
        } settings;
    } family;
    const Channel &getByIndex(int index)
    {
        assert(index == 2);
        return family;
    }
} channels;

struct Haptics {
    unsigned starts = 0;
    void setWaveform(int, int) {}
    void go() { ++starts; }
    void stop() {}
} drv;

#ifdef T_LORA_PAGER
// The separate keyboard replay supplies the real keypad and raw FIFO.
struct Keyboard { void capturePendingPagerKeys() {} };
Keyboard *cardKbI2cImpl = nullptr;
struct Wheel { uint32_t settledPendingPress() const { return 0; } };
Wheel *rotaryEncoderImpl = nullptr;
#endif

class ExternalNotificationModule
{
  public:
    void notifyFamilyMessage(const meshtastic_MeshPacket &packet, bool visibleBeforeArrival);
    void familyMessagePainted(uint32_t sender, uint32_t packetId);
    void familyReminderSettingsChanged();
    int32_t familyAlertSleepBudgetMs(uint32_t now);
    bool wantPacket(const meshtastic_MeshPacket *packet);
    void setMute(bool mute);
    int32_t runOnce();
    bool pending() const { return familyReminder.pending(); }

    int32_t scheduled = INT32_MAX;

  private:
    reminder::Context familyReminderContext() const;
    void setIntervalFromNow(int32_t delay) { scheduled = delay; }
    void playFamilyAlert(uint32_t generation);

    bool isSilenced = false;
    bool familySoundPlaying = false;
    uint32_t familySoundGeneration = 0;
    reminder::Episode familyReminder;
};

#include "reminder-methods.inc"
