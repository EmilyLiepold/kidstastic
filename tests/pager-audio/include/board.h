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
    bool canSleep = false;
};
} // namespace concurrency
void setCPUFast(bool);
class ExtensionIOXL9555
{
  public:
    void digitalWrite(int, int);
};
class ESP8266SAM
{
  public:
    void Say(AudioOutput *, const char *);
};
constexpr int EXPANDS_AMP_EN = 13, HIGH = 1, LOW = 0;
constexpr int DAC_I2S_BCK = 11, DAC_I2S_WS = 18, DAC_I2S_DOUT = 45, DAC_I2S_MCLK = 10;
