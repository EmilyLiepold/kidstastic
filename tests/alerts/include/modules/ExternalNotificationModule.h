#pragma once

struct ExternalNotificationModule {
    int stops = 0;
    void stopNow() { ++stops; }
};
extern ExternalNotificationModule *externalNotificationModule;
