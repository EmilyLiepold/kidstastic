#pragma once
#include "Arduino.h"
#include <AudioOutput.h>

namespace concurrency
{
class OSThread
{
  public:
    static inline unsigned registered = 0;
    OSThread(const char *, uint32_t = 0, const void *controller = &registered) { registered += controller != nullptr; }
    virtual int32_t runOnce() = 0;
    virtual ~OSThread() = default;
    int32_t disable() { enabled = false; return INT32_MAX; }
    void setIntervalFromNow(unsigned long) {}
    bool enabled = true;
    bool canSleep = false;
};
struct Controller {
    OSThread *task = nullptr;
    bool add(OSThread *service) { task = service; ++OSThread::registered; return true; }
    void remove(OSThread *) { task = nullptr; --OSThread::registered; }
    int32_t poll() { return task && task->enabled ? task->runOnce() : INT32_MAX; }
};
inline Controller mainController;
} // namespace concurrency
void setCPUFast(bool);
class ExtensionIOXL9555
{
  public:
    void digitalWrite(int, int);
};
constexpr int EXPANDS_AMP_EN = 13, HIGH = 1, LOW = 0;
constexpr int DAC_I2S_BCK = 11, DAC_I2S_WS = 18, DAC_I2S_DOUT = 45, DAC_I2S_MCLK = 10;
