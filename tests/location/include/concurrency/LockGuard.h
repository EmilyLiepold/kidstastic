#pragma once

#include <mutex>

namespace concurrency
{
using Lock = std::mutex;

class LockGuard
{
  public:
    explicit LockGuard(Lock *lock) : guard(*lock) {}

  private:
    std::lock_guard<Lock> guard;
};
} // namespace concurrency
