#pragma once
#include "concurrency/LockGuard.h"
inline concurrency::Lock fsLock;
inline auto *spiLock = &fsLock;
