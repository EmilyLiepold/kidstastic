#pragma once

#include <cassert>
#include <cstdint>
#include <Thread.h>

namespace concurrency
{
struct MainDelay {
    unsigned irqSignals = 0;
    void interruptFromISR(uint32_t *woke) { ++irqSignals; *woke = 1; }
};
inline MainDelay mainDelay;

class OSThread : public Thread
{
  public:
    explicit OSThread(const char *) {}
    virtual ~OSThread() = default;
    void setIntervalFromNow(unsigned long interval) { assert(interval == 0); _cached_next_run = millis(); ++expedited; }
    unsigned expedited = 0;

  protected:
    void run() override { const auto delay = runOnce(); runned(); setInterval(delay); }
    virtual int32_t runOnce() = 0;
};
} // namespace concurrency
