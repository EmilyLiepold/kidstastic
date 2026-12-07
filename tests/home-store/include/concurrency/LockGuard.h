#pragma once

#include <mutex>

namespace concurrency
{

using Lock = std::mutex;

class LockGuard : std::lock_guard<Lock>
{
  public:
    explicit LockGuard(Lock *lock) : std::lock_guard<Lock>(*lock) {}
};

} // namespace concurrency
