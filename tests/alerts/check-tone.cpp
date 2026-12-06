#include "AudioGeneratorRTTTL.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <vector>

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
    std::vector<int> noteStarts;
    std::vector<int> noteLengths;
    int samples = 0;
    bool playing = false;
    bool begin() override { return true; }
    bool ConsumeSample(int16_t pair[2]) override
    {
        assert(pair[0] == pair[1]);
        const bool voiced = pair[0] != 0;
        if (voiced && !playing) {
            noteStarts.push_back(samples);
            noteLengths.push_back(0);
        }
        if (voiced)
            ++noteLengths.back();
        playing = voiced;
        ++samples;
        return true;
    }
};

int main()
{
    ToneFile input;
    Capture capture;
    AudioGeneratorRTTTL generator;
    assert(generator.begin(&input, &capture));
    int iterations = 0;
    while (generator.loop())
        assert(++iterations < 16);
    assert(capture.noteStarts.size() == 4);
    const int gapWithinPair = capture.noteStarts[1] - capture.noteStarts[0] - capture.noteLengths[0];
    const int gapBetweenPairs = capture.noteStarts[2] - capture.noteStarts[1] - capture.noteLengths[1];
    assert(gapWithinPair > 0 && gapBetweenPairs > 3 * gapWithinPair);
    for (const int length : capture.noteLengths)
        assert(length > 1500 && length < 2000);
    assert(capture.samples > 12000 && capture.samples < 14000);
    std::printf("Stock RTTTL generator rendered four pulses in %.0f ms\n", 1000.0 * capture.samples / 22050);
}
