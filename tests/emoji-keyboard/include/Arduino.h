#pragma once

#include <cstdint>
#include <string>

inline constexpr uint8_t LOW = 0;
inline constexpr uint8_t HIGH = 1;
inline constexpr uint8_t OUTPUT = 1;
inline constexpr uint8_t INPUT_PULLUP = 2;
inline constexpr uint8_t RISING = 1;
inline constexpr uint8_t FALLING = 2;

class String : public std::string
{
  public:
    using std::string::string;
    void concat(char key) { push_back(key); }
    char charAt(std::size_t index) const { return at(index); }
    void remove(std::size_t index, std::size_t count) { erase(index, count); }
};

uint32_t millis();
#define IRAM_ATTR
constexpr int pdFALSE = 0;
void attachInterruptArg(uint8_t pin, void (*handler)(void *), void *argument, int mode);
void detachInterrupt(uint8_t pin);
int digitalRead(uint8_t pin);
void ledcWrite(uint8_t, uint32_t brightness);
inline void delay(uint32_t) {}
inline void ledcSetup(uint8_t, uint32_t, uint8_t) {}
inline void ledcAttachPin(uint8_t, uint8_t) {}
