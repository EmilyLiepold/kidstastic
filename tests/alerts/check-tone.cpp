#include "AudioGeneratorRTTTL.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <vector>

namespace graphics::PagerFamilyAlerts
{
enum class Mode { Off, Vibrate, Sound };
static Mode mode = Mode::Off;
Mode getMode() { return mode; }
} // namespace graphics::PagerFamilyAlerts

namespace
{

constexpr int SAMPLE_RATE = 22050;

struct ToneFile : AudioFileSource {
    std::string_view data = FAMILY_TONE;
    bool isOpen() override { return true; }
    uint32_t getSize() override { return static_cast<uint32_t>(data.size()); }
    uint32_t read(void *buffer, uint32_t length) override
    {
        assert(length == data.size());
        std::memcpy(buffer, data.data(), length);
        return length;
    }
};

struct Capture : AudioOutput {
    struct Pulse {
        int start;
        int length = 0;
        int transitions = 0;
    };

    std::vector<Pulse> pulses;
    int samples = 0;
    int16_t previousSample = 0;

    bool begin() override { return true; }
    bool ConsumeSample(int16_t pair[2]) override
    {
        assert(pair[0] == pair[1]);
        if (pair[0] != 0) {
            if (!previousSample)
                pulses.push_back({samples});
            else if (pair[0] != previousSample)
                ++pulses.back().transitions;
            ++pulses.back().length;
        }
        previousSample = pair[0];
        ++samples;
        return true;
    }
};

struct HapticDriver {
    std::array<uint8_t, 2> waveform{0xff, 0xff};
    unsigned waveformWrites = 0;
    unsigned starts = 0;

    void setWaveform(uint8_t slot, uint8_t effect)
    {
        assert(slot < waveform.size());
        waveform[slot] = effect;
        ++waveformWrites;
    }
    void go() { ++starts; }
};

struct Speaker {
    std::string_view tone;
    unsigned starts = 0;
    void stop() {}

    void beginRttl(const char *data)
    {
        tone = data;
        ++starts;
    }
};

HapticDriver drv;
Speaker *audioThread = nullptr;
constexpr char familyRingtone[] = FAMILY_TONE;

class ExternalNotificationModule
{
  public:
    void playFamilyAlert(uint32_t generation);

  private:
    bool familySoundPlaying = false;
    uint32_t familySoundGeneration = 0;
};

#include "family-alert-output.inc"

void checkFamilyOutputs()
{
    using graphics::PagerFamilyAlerts::Mode;
    using graphics::PagerFamilyAlerts::mode;

    ExternalNotificationModule notifications;
    Speaker speaker;
    audioThread = &speaker;
    notifications.playFamilyAlert(17);
    assert(drv.waveformWrites == 0 && drv.starts == 0 && speaker.starts == 0);

    mode = Mode::Vibrate;
    notifications.playFamilyAlert(17);
    assert(drv.waveformWrites == 2 && drv.waveform[0] == 14 && drv.waveform[1] == 0 && drv.starts == 1);
    assert(speaker.starts == 0);

    mode = Mode::Sound;
    audioThread = nullptr;
    notifications.playFamilyAlert(17);
    assert(drv.waveformWrites == 2 && drv.starts == 1 && speaker.starts == 0);

    audioThread = &speaker;
    notifications.playFamilyAlert(17);
    notifications.playFamilyAlert(17);
    assert(drv.waveformWrites == 2 && drv.starts == 1 && speaker.starts == 1 && speaker.tone == FAMILY_TONE);

    mode = Mode::Off;
    notifications.playFamilyAlert(17);
    assert(drv.waveformWrites == 2 && drv.starts == 1 && speaker.starts == 1);
    audioThread = nullptr;
    std::puts("Family Vibrate drives only the motor, Sound drives only the speaker, and Off drives neither.");
}

} // namespace

int main()
{
    ToneFile input;
    Capture capture;
    AudioGeneratorRTTTL generator;
    assert(generator.begin(&input, &capture));
    int iterations = 0;
    while (generator.loop())
        assert(++iterations < 16);

    const auto &pulses = capture.pulses;
    assert(pulses.size() == 4);
    const int firstGap = pulses[1].start - pulses[0].start - pulses[0].length;
    const int betweenPairs = pulses[2].start - pulses[1].start - pulses[1].length;
    const int secondGap = pulses[3].start - pulses[2].start - pulses[2].length;
    assert(firstGap > 0 && secondGap == firstGap && betweenPairs > 3 * firstGap);
    for (const auto &pulse : pulses)
        assert(1000 * pulse.length / SAMPLE_RATE >= 170 && 1000 * pulse.length / SAMPLE_RATE <= 210);
    assert(pulses[0].transitions == pulses[2].transitions && pulses[1].transitions == pulses[3].transitions);
    assert(pulses[0].transitions < pulses[1].transitions);
    const double durationMs = 1000.0 * capture.samples / SAMPLE_RATE;
    assert(durationMs >= 1000 && durationMs <= 1200);
    std::printf("Stock RTTTL generator rendered four pulses in %.0f ms\n", durationMs);
    checkFamilyOutputs();
}
