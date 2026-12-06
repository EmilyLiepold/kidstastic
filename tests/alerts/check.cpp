#include "NodeDB.h"
#include "graphics/PagerFamilyAlerts.h"
#include "modules/ExternalNotificationModule.h"
#include <cassert>
#include <cstdio>

NodeDB database;
NodeDB *nodeDB = &database;
meshtastic_LocalModuleConfig moduleConfig{};
ExternalNotificationModule notifications;
ExternalNotificationModule *externalNotificationModule = &notifications;

using namespace graphics::PagerFamilyAlerts;

int main()
{
    auto &settings = moduleConfig.external_notification;
    assert(getMode() == Mode::Off);
    assert(setMode(Mode::Off) && !database.saves && !notifications.stops);

    assert(setMode(Mode::Vibrate));
    assert(getMode() == Mode::Vibrate);
    assert(moduleConfig.has_external_notification && settings.enabled);
    assert(settings.alert_message_vibra && !settings.alert_message_buzzer && !settings.alert_bell_buzzer);
    assert(database.saves == 1 && database.lastSegment == SEGMENT_MODULECONFIG && notifications.stops == 1);

    database.canSave = false;
    assert(!setMode(Mode::Sound));
    assert(getMode() == Mode::Vibrate && settings.alert_message_vibra);
    assert(database.saves == 2 && notifications.stops == 1);

    database.canSave = true;
    settings.alert_bell_vibra = true;
    assert(setMode(Mode::Sound));
    assert(getMode() == Mode::Sound && settings.alert_message_buzzer && settings.use_i2s_as_buzzer);
    assert(!settings.alert_message_vibra && !settings.alert_bell_vibra && !settings.alert_bell_buzzer);
    assert(notifications.stops == 2);

    assert(setMode(Mode::Off));
    assert(getMode() == Mode::Off && !settings.enabled && !settings.alert_message_buzzer);
    assert(notifications.stops == 3);
    std::puts("Notification selection, saved settings, and failed-save rollback passed");
}
