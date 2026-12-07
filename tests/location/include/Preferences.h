#pragma once

#include <cassert>
#include <cstring>

struct Preferences {
    static inline bool stored = false;
    static inline bool hasStored = false;
    static inline bool failOpen = false;
    static inline bool failWrite = false;
    static inline unsigned writes = 0;

    bool begin(const char *name, bool)
    {
        assert(std::strcmp(name, "family-pager") == 0);
        return !failOpen;
    }

    bool getBool(const char *key, bool fallback)
    {
        assert(std::strcmp(key, "share-location") == 0);
        return hasStored ? stored : fallback;
    }

    std::size_t putBool(const char *key, bool value)
    {
        assert(std::strcmp(key, "share-location") == 0);
        ++writes;
        if (failWrite)
            return 0;
        stored = value;
        hasStored = true;
        return 1;
    }

    void end() {}
};
