#pragma once
extern bool safePower;
inline bool powerHAL_isPowerLevelSafe() { return safePower; }
