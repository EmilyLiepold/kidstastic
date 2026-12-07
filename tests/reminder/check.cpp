#include "graphics/PagerFamilyAlerts.h"
#include "graphics/PagerFamilyReminder.h"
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

struct Audio {
    bool isPlaying() const { return false; }
    void stop() { assert(false); }
} audio;
Audio *audioThread = &audio;

class ExternalNotificationModule
{
  public:
    void notifyFamilyMessage(const meshtastic_MeshPacket &packet, bool visibleBeforeArrival);
    void familyMessagePainted(uint32_t sender, uint32_t packetId);
    void familyReminderSettingsChanged();
    bool wantPacket(const meshtastic_MeshPacket *packet);
    void setMute(bool mute);
    int32_t runOnce();
    bool pending() const { return familyReminder.pending(); }

    unsigned vibrations = 0;
    unsigned sounds = 0;
    int32_t scheduled = INT32_MAX;

  private:
    reminder::Context familyReminderContext() const;
    void setIntervalFromNow(int32_t delay) { scheduled = delay; }
    void playFamilyAlert()
    {
        assert(mode != alerts::Mode::Off);
        if (mode == alerts::Mode::Vibrate)
            ++vibrations;
        else
            ++sounds;
    }

    bool isSilenced = false;
    bool familySoundPlaying = false;
    reminder::Episode familyReminder;
};

#include "reminder-methods.inc"

void resetSettings()
{
    now = 0;
    scope = 17;
    mode = alerts::Mode::Vibrate;
    channels = {};
}

void testBurstAndClockWrap()
{
    resetSettings();
    ExternalNotificationModule notifications;
    const uint32_t first = UINT32_MAX - 50000;
    now = first;
    assert(!notifications.wantPacket(nullptr));
    notifications.notifyFamilyMessage({100, 1}, false);
    assert(notifications.vibrations == 1 && notifications.scheduled == 0);
    assert(notifications.runOnce() == REPEAT_MS);
    now = first + 20000;
    notifications.notifyFamilyMessage({100, 1}, false);
    notifications.notifyFamilyMessage({101, 1}, false);
    assert(notifications.vibrations == 2 && notifications.runOnce() == REPEAT_MS - 20000);
    notifications.familyMessagePainted(101, 1);
    now = first + REPEAT_MS - 1;
    assert(notifications.runOnce() == 1 && notifications.vibrations == 2);
    now = first + REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 3);
    now += 1000;
    notifications.notifyFamilyMessage({100, 2}, false);
    assert(notifications.vibrations == 4 && !notifications.pending());
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 4);
}

void testReadingAndLocalInput()
{
    resetSettings();
    ExternalNotificationModule notifications;
    notifications.notifyFamilyMessage({100, 1}, true);
    notifications.notifyFamilyMessage({100, 2}, true);
    notifications.familyMessagePainted(100, 1);
    assert(notifications.pending());
    notifications.familyMessagePainted(100, 2);
    assert(!notifications.pending() && notifications.scheduled == INT32_MAX);
    now = REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 2);

    notifications.notifyFamilyMessage({100, 3}, false);
    notifications.notifyFamilyMessage({100, 4}, true);
    notifications.familyMessagePainted(100, 4);
    assert(notifications.pending());
    now += 55000;
    reminder::onLocalInput();
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 4);
    notifications.notifyFamilyMessage({100, 3}, false);
    assert(!notifications.pending());
    notifications.notifyFamilyMessage({100, 5}, false);
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 6);
}

void testMuteOffAndRekey()
{
    resetSettings();
    ExternalNotificationModule notifications;
    notifications.notifyFamilyMessage({100, 1}, false);
    now = 200;
    notifications.setMute(true);
    notifications.notifyFamilyMessage({100, 2}, false);
    notifications.setMute(false);
    notifications.notifyFamilyMessage({100, 2}, false);
    now = REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 1);

    notifications.notifyFamilyMessage({100, 3}, false);
    channels.family.settings.module_settings.is_muted = true;
    notifications.familyReminderSettingsChanged();
    channels.family.settings.module_settings.is_muted = false;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 2);

    notifications.notifyFamilyMessage({100, 4}, false);
    mode = alerts::Mode::Off;
    notifications.familyReminderSettingsChanged();
    mode = alerts::Mode::Sound;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.sounds == 0);
    notifications.notifyFamilyMessage({100, 5}, false);
    mode = alerts::Mode::Vibrate;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.sounds == 1 && notifications.vibrations == 4);

    reminder::onLocalInput();
    notifications.notifyFamilyMessage({100, 6}, false);
    ++scope;
    notifications.familyReminderSettingsChanged();
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 5);

    notifications.notifyFamilyMessage({100, 6}, false);
    scope = 0;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 6);
}

void testOnlyPrivateText()
{
    resetSettings();
    ExternalNotificationModule notifications;
    notifications.notifyFamilyMessage({100, 1, 1}, false);
    notifications.notifyFamilyMessage({100, 2, 2, false}, false);
    notifications.notifyFamilyMessage({55, 3}, false);
    notifications.notifyFamilyMessage({0, 4}, false);
    assert(notifications.vibrations == 0 && !notifications.pending());
    notifications.notifyFamilyMessage({100, 6}, false);
    ExternalNotificationModule rebooted;
    now += REPEAT_MS;
    assert(rebooted.runOnce() == INT32_MAX && rebooted.vibrations == 0);

    mode = alerts::Mode::Off;
    assert(notifications.runOnce() == INT32_MAX && notifications.vibrations == 1);
}

int main()
{
    testBurstAndClockWrap();
    testReadingAndLocalInput();
    testMuteOffAndRekey();
    testOnlyPrivateText();
    std::cout << "Family unread reminder scheduler, local cancellation, mute, and private ingress checks passed\n";
}
