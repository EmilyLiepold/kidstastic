#pragma once
#include "meshtastic/localonly.pb.h"

constexpr int SEGMENT_MODULECONFIG = 4;
struct NodeDB {
    bool canSave = true;
    int saves = 0;
    int lastSegment = 0;
    bool saveToDisk(int segment)
    {
        ++saves;
        lastSegment = segment;
        return canSave;
    }
};
extern NodeDB *nodeDB;
extern meshtastic_LocalModuleConfig moduleConfig;
