struct Audio {
    bool busy = false;
    unsigned starts = 0, stops = 0;
    void beginRttl(const char *) { ++starts; }
    bool isPlaying() const { return busy; }
    void stop() { ++stops; busy = false; }
} audio;
Audio *audioThread = &audio;
static constexpr char familyRingtone[] = "test";
#include "fixture.h"


void resetSettings()
{
    now = 0;
    scope = 17;
    mode = alerts::Mode::Vibrate;
    channels = {};
    drv = {};
    audio = {};
}

void testBurstAndClockWrap()
{
    resetSettings();
    ExternalNotificationModule notifications;
    const uint32_t first = UINT32_MAX - 50000;
    now = first;
    assert(!notifications.wantPacket(nullptr));
    notifications.notifyFamilyMessage({100, 1}, false);
    assert(drv.starts == 1 && notifications.scheduled == 0);
    assert(notifications.runOnce() == REPEAT_MS);
    now = first + 20000;
    notifications.notifyFamilyMessage({100, 1}, false);
    notifications.notifyFamilyMessage({101, 1}, false);
    assert(drv.starts == 2 && notifications.runOnce() == REPEAT_MS - 20000);
    now = first + REPEAT_MS - 1;
    assert(notifications.runOnce() == 1 && drv.starts == 2);
    now = first + REPEAT_MS;
    assert(notifications.runOnce() == REPEAT_MS && drv.starts == 3);
    now += 1000;
    notifications.notifyFamilyMessage({100, 2}, false);
    assert(drv.starts == 4 && notifications.pending());
    now = first + 2 * REPEAT_MS;
    assert(notifications.runOnce() == REPEAT_MS && drv.starts == 5);
    now = first + 3 * REPEAT_MS;
    assert(notifications.runOnce() == REPEAT_MS && drv.starts == 6);
    notifications.familyConversationRead();
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 6);
}

void testReadingAndLocalInput()
{
    resetSettings();
    ExternalNotificationModule notifications;
    notifications.notifyFamilyMessage({100, 1}, true);
    notifications.notifyFamilyMessage({100, 2}, true);
    notifications.familyConversationRead(); // The UI only sends this after presenting all unread rows.
    assert(!notifications.pending() && notifications.scheduled == INT32_MAX);
    now = REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 2);

    notifications.notifyFamilyMessage({100, 3}, false);
    now += 55000;
    reminder::onLocalInput(); // A key in another screen is not a read.
    assert(notifications.runOnce() == 65000 && drv.starts == 3);
    notifications.notifyFamilyMessage({100, 3}, false);
    assert(drv.starts == 3 && notifications.pending());
    now += 65000;
    assert(notifications.runOnce() == REPEAT_MS && drv.starts == 4);
    notifications.familyConversationRead();
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 4);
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
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 1);

    notifications.notifyFamilyMessage({100, 3}, false);
    channels.family.settings.module_settings.is_muted = true;
    notifications.familyReminderSettingsChanged();
    channels.family.settings.module_settings.is_muted = false;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 2);

    notifications.notifyFamilyMessage({100, 4}, false);
    mode = alerts::Mode::Off;
    notifications.familyReminderSettingsChanged();
    mode = alerts::Mode::Sound;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && audio.starts == 0);
    notifications.notifyFamilyMessage({100, 5}, false);
    mode = alerts::Mode::Vibrate;
    now += REPEAT_MS;
    assert(notifications.runOnce() == REPEAT_MS && audio.starts == 1 && drv.starts == 4);

    ++now; // A later arrival is separate from the repeat in the preceding tick.
    reminder::onLocalInput();
    notifications.notifyFamilyMessage({100, 6}, false);
    ++scope;
    notifications.familyReminderSettingsChanged();
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 5);

    notifications.notifyFamilyMessage({100, 6}, false);
    scope = 0;
    now += REPEAT_MS;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 6);
}

void testOnlyPrivateText()
{
    resetSettings();
    ExternalNotificationModule notifications;
    notifications.notifyFamilyMessage({100, 1, 1}, false);
    notifications.notifyFamilyMessage({100, 2, 2, false}, false);
    notifications.notifyFamilyMessage({55, 3}, false);
    notifications.notifyFamilyMessage({0, 4}, false);
    assert(drv.starts == 0 && !notifications.pending());
    notifications.notifyFamilyMessage({100, 6}, false);
    ExternalNotificationModule rebooted;
    now += REPEAT_MS;
    assert(rebooted.runOnce() == INT32_MAX && drv.starts == 1);

    mode = alerts::Mode::Off;
    assert(notifications.runOnce() == INT32_MAX && drv.starts == 1);
}

void testActiveSoundAndSettings()
{
    resetSettings();
    mode = alerts::Mode::Sound;
    audio.busy = true;
    ExternalNotificationModule notifications;
    for (int packet = 1; packet <= 20; ++packet) {
        notifications.notifyFamilyMessage({100, static_cast<unsigned>(packet)}, false);
        notifications.notifyFamilyMessage({100, static_cast<unsigned>(packet)}, false);
        assert(notifications.runOnce() == i2sPlaybackPollMs);
        now += 5;
    }
    assert(audio.starts == 1 && audio.stops == 0);

    // Even if sound is re-enabled before the next poll, old queued audio stays cancelled.
    notifications.setMute(true);
    notifications.setMute(false);
    assert(notifications.runOnce() == INT32_MAX && audio.stops == 1 && !notifications.pending());
    notifications.notifyFamilyMessage({100, 21}, false);
    assert(audio.starts == 2);
    audio.busy = true;
    ++scope;
    notifications.familyReminderSettingsChanged();
    // An authorized arrival on the new key can start before the scheduled cleanup runs.
    notifications.notifyFamilyMessage({100, 21}, false);
    assert(audio.stops == 2 && audio.starts == 3 && notifications.pending());
    audio.busy = true;
    ++scope;
    assert(notifications.runOnce() == INT32_MAX && audio.stops == 3);

    audio.busy = true;
    notifications.notifyFamilyMessage({100, 22}, false);
    mode = alerts::Mode::Vibrate;
    notifications.familyReminderSettingsChanged();
    mode = alerts::Mode::Sound;
    assert(notifications.runOnce() == REPEAT_MS && audio.stops == 4);
    now += REPEAT_MS;
    mode = alerts::Mode::Vibrate;
    assert(notifications.runOnce() == REPEAT_MS && drv.starts == 1);
}

void testDeadlineCollision()
{
    for (const bool timerFirst : {false, true}) {
        resetSettings();
        ExternalNotificationModule notifications;
        now = UINT32_MAX - 65000;
        notifications.notifyFamilyMessage({100, 1}, false);
        now += REPEAT_MS;
        if (timerFirst)
            assert(notifications.runOnce() == REPEAT_MS);
        notifications.notifyFamilyMessage({101, 2}, false);
        assert(notifications.runOnce() == REPEAT_MS && notifications.pending());
        assert(drv.starts == 2); // initial, then one vibration at the shared deadline
        ++now;
        notifications.notifyFamilyMessage({101, 3}, false);
        assert(drv.starts == 3); // a later arrival still signals immediately
    }
    resetSettings();
    ExternalNotificationModule notifications;
    notifications.notifyFamilyMessage({100, 1}, false);
    now += REPEAT_MS - 1;
    mode = alerts::Mode::Sound;
    audio.busy = true;
    notifications.notifyFamilyMessage({100, 2}, false);
    assert(notifications.runOnce() == 1);
    ++now;
    assert(notifications.runOnce() == i2sPlaybackPollMs && audio.starts == 1 && notifications.pending());
    mode = alerts::Mode::Off;
    assert(notifications.runOnce() == INT32_MAX && audio.stops == 1);
}

#include "sleep-check.h"

int main()
{
    testSleepingPager();
    testBurstAndClockWrap();
    testReadingAndLocalInput();
    testMuteOffAndRekey();
    testOnlyPrivateText();
    testActiveSoundAndSettings();
    testDeadlineCollision();
    std::cout << "Family unread reminder scheduler, local cancellation, mute, and private ingress checks passed\n";
}
