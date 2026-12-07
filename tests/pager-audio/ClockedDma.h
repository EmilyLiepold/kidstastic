#pragma once
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

// ESP-IDF 4.4.7 TX with auto-clear. Each completed descriptor returns to
// the free queue (capacity = ring length minus one). Model frame tags so an
// intentional silent note remains distinct from an underrun.
class ClockedDma
{
  public:
    explicit ClockedDma(const std::vector<uint8_t> &wave) : expected(wave) {}

    void install(size_t descriptors) {
        ring.assign(descriptorFrames * descriptors, -1);
        free.clear();
        readIndex = writeIndex = fraction = 0;
        writeOffset = descriptorFrames;
    }
    void clear() { std::fill(ring.begin(), ring.end(), -1); }

    size_t write(const uint8_t *data, size_t bytes)
    {
        assert(bytes % 4 == 0);
        size_t done = 0;
        while (done < bytes) {
            if (writeOffset == descriptorFrames) {
                if (free.empty())
                    break;
                writeIndex = free.front();
                free.pop_front();
                writeOffset = 0;
            }
            if (4 * submitted < expected.size())
                assert(std::memcmp(&expected[4 * submitted], data + done, 4) == 0);
            ring[writeIndex * descriptorFrames + writeOffset++] = submitted++;
            done += 4;
        }
        return done;
    }

    void advance(uint32_t ms)
    {
        fraction += 22050 * ms;
        for (; fraction >= 1000; fraction -= 1000) {
            output.push_back(ring[readIndex]);
            ++readIndex;
            if (readIndex % descriptorFrames == 0) {
                auto descriptor = readIndex / descriptorFrames - 1;
                std::fill_n(ring.begin() + descriptor * descriptorFrames, descriptorFrames, -1);
                if (free.size() == ring.size() / descriptorFrames - 1)
                    free.pop_front();
                free.push_back(descriptor);
                readIndex %= ring.size();
            }
        }
    }

    struct Result {
        unsigned missing = 0, gaps = 0, gapFrames = 0, midNoteGaps = 0;
    };

    Result result() const
    {
        const int total = expected.size() / 4;
        const auto first = std::find_if(output.begin(), output.end(), [](int frame) { return frame >= 0; });
        int next = 0;
        bool inGap = false;
        Result result;
        for (auto it = first; it != output.end() && next < total; ++it) {
            if (*it < 0) {
                ++result.gapFrames;
                if (!inGap) {
                    ++result.gaps;
                    const auto voiced = [&](int frame) { return expected[4 * frame] || expected[4 * frame + 1]; };
                    result.midNoteGaps += next > 0 && voiced(next - 1) && voiced(next);
                    inGap = true;
                }
            } else {
                inGap = false;
                if (*it >= next) {
                    const int end = std::min(*it, total);
                    result.missing += end - next;
                    next = end + 1;
                } else {
                    ++result.missing; // unexpected replay of a consumed frame
                }
            }
        }
        if (next < total)
            result.missing += total - next;
        return result;
    }

  private:
    static constexpr size_t descriptorFrames = 128;
    const std::vector<uint8_t> &expected;
    std::vector<int> ring;
    std::deque<size_t> free;
    std::vector<int> output;
    size_t readIndex = 0, writeIndex = 0, writeOffset = descriptorFrames;
    unsigned fraction = 0;
    int submitted = 0;
};
