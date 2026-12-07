#include "AudioThread.h"
#include <algorithm>
#include <cassert>
#include <deque>
#include <vector>

namespace
{
constexpr size_t dmaBytes = 8 * 128 * 4;
constexpr size_t drainBytes = dmaBytes + 128 * 4;
struct Driver {
    size_t available = dmaBytes, limit = dmaBytes, calls = 0, stalls = 0, partials = 0;
    size_t payloadBytes = SIZE_MAX, stopAt = SIZE_MAX, drainCalls = 0;
    bool installed = false, writeError = false;
    std::vector<uint8_t> pcm, played;
    std::deque<uint8_t> queued;
} driver;
uint32_t clockMs;
bool amplifier = false;
constexpr char customTone[] = "Custom:d=16,o=5,b=127:g.,p,8c6,32a#4";
}

Print logger;
Print *audioLogger = &logger;
ExtensionIOXL9555 io;
void delay(unsigned long) { assert(false && "audio pump blocked"); }
void setCPUFast(bool) {}
void ExtensionIOXL9555::digitalWrite(int pin, int value)
{
    assert(pin == EXPANDS_AMP_EN);
    amplifier = value == HIGH;
}
void i2s_set_pin(int port, const i2s_pin_config_t *pins)
{
    assert(port == 1 && pins->mck_io_num == DAC_I2S_MCLK && pins->ws_io_num == DAC_I2S_WS);
    assert(pins->bck_io_num == DAC_I2S_BCK && pins->data_out_num == DAC_I2S_DOUT);
}
void i2s_set_sample_rates(int port, int rate) { assert(port == 1 && driver.installed && rate == 22050); }
int i2s_driver_install(int port, const i2s_config_t *cfg, int, void *)
{
    assert(port == 1 && !driver.installed && cfg->dma_buf_count == 8 && cfg->dma_buf_len == 128);
    driver.installed = true;
    return ESP_OK;
}
void i2s_zero_dma_buffer(int port)
{
    assert(port == 1 && driver.installed);
    driver.queued.clear();
}
void i2s_driver_uninstall(int port)
{
    assert(port == 1 && driver.installed);
    driver.installed = false;
}
int i2s_write(int port, const void *data, size_t bytes, size_t *written, int wait)
{
    assert(port == 1 && driver.installed && bytes && wait == 0);
    ++driver.calls;
    driver.drainCalls += driver.pcm.size() >= driver.payloadBytes;
    if (driver.writeError) {
        *written = 0;
        return -1;
    }
    *written = std::min({bytes, driver.available, driver.limit, driver.stopAt - driver.pcm.size(), dmaBytes - driver.queued.size()});
    driver.stalls += !*written;
    driver.partials += *written && *written < bytes;
    const auto *src = static_cast<const uint8_t *>(data);
    driver.pcm.insert(driver.pcm.end(), src, src + *written);
    driver.queued.insert(driver.queued.end(), src, src + *written);
    driver.available -= *written;
    return ESP_OK;
}
void ESP8266SAM::Say(AudioOutput *out, const char *)
{
    // Same entry and sample format as SAM. It leaves the port installed.
    assert(amplifier);
    out->SetRate(22050);
    out->SetChannels(1);
    assert(out->begin());
    const size_t calls = driver.calls;
    int16_t speech[2] = {4096, 0};
    assert(out->ConsumeSample(speech) && driver.calls == calls + 1);
    const uint32_t expected = 768 | (768u << 16);
    assert(!std::memcmp(driver.pcm.data() + driver.pcm.size() - 4, &expected, 4));
}

void tick()
{
    // At 22.05 kHz about 551 stereo frames leave the DMA queue each 25-ms poll.
    clockMs += 25;
    const size_t bytes = std::min<size_t>(551 * 4, driver.queued.size());
    driver.played.insert(driver.played.end(), driver.queued.begin(), driver.queued.begin() + bytes);
    driver.queued.erase(driver.queued.begin(), driver.queued.begin() + bytes);
    driver.available = std::min(dmaBytes, driver.available + 551 * 4);
}

template <typename Pump> void play(Pump pump)
{
    for (size_t polls = 0; pump(); ++polls) {
        assert(polls < 6000);
        tick();
    }
}

Driver reference(const char *tone)
{
    driver = {};
    AudioOutputI2S stock(1, AudioOutputI2S::EXTERNAL_I2S);
    stock.SetMclk(false);
    stock.SetPinout(DAC_I2S_BCK, DAC_I2S_WS, DAC_I2S_DOUT, DAC_I2S_MCLK);
    stock.SetGain(0.2f);
    AudioFileSourcePROGMEM file(tone, std::strlen(tone) + 1);
    AudioGeneratorRTTTL decoder;
    assert(decoder.begin(&file, &stock));
    play([&] { return decoder.isRunning() && decoder.loop(); });
    assert(decoder.stop() && !driver.installed && driver.stalls > 0);
    return driver;
}

Driver buffered(AudioThread &audio, const char *tone, size_t limit, size_t payloadBytes)
{
    driver = {};
    driver.limit = limit;
    driver.payloadBytes = payloadBytes;
    audio.beginRttl(tone);
    assert(amplifier && driver.installed);
    play([&] { return audio.isPlaying(); });
    audio.stop();
    assert(!amplifier && !driver.installed && !audio.isPlaying());
    return driver;
}

void checkPlayout(const std::vector<uint8_t> &expected)
{
    assert(driver.pcm.size() == expected.size() + drainBytes && driver.played.size() >= expected.size());
    assert(std::equal(expected.begin(), expected.end(), driver.pcm.begin()));
    assert(std::equal(expected.begin(), expected.end(), driver.played.begin()));
    assert(std::all_of(driver.pcm.begin() + expected.size(), driver.pcm.end(), [](uint8_t byte) { return byte == 0; }));
}

int main()
{
    AudioThread audio;
    assert(!concurrency::OSThread::registered);
    for (const auto *tone : {FAMILY_TONE, static_cast<const char *>(customTone)}) {
        const auto stock = reference(tone);
        const auto batch = buffered(audio, tone, dmaBytes, stock.pcm.size());
        checkPlayout(stock.pcm);
        assert(batch.calls * 20 < stock.calls && batch.stalls);
        std::printf("%zu stereo frames: %zu stock driver writes, %zu batched PCM + %zu drain writes (%zu silent frames)\n",
                    stock.pcm.size() / 4, stock.calls, batch.calls - batch.drainCalls, batch.drainCalls, drainBytes / 4);
        // A byte-short write, including one splitting a stereo frame.
        const auto partial = buffered(audio, tone, 13, stock.pcm.size());
        assert(partial.partials);
        checkPlayout(stock.pcm);
    }
    const auto original = reference(customTone);
    const auto &expected = original.pcm;
    assert(expected.back() != 0 && original.played.size() < expected.size());
    driver = {};
    driver.stopAt = expected.size() - 4;
    audio.beginRttl(customTone);
    for (int poll = 0; poll < 50; ++poll) {
        assert(audio.isPlaying() && amplifier);
        tick();
    }
    assert(driver.pcm.size() == expected.size() - 4);
    driver.stopAt = expected.size();
    assert(audio.isPlaying() && driver.pcm == expected && driver.played.size() == expected.size() - 4);
    driver.stopAt = SIZE_MAX;
    clockMs = UINT32_MAX - 10;
    play([&] { return audio.isPlaying(); });
    assert(clockMs < 100 && amplifier);
    audio.stop();
    checkPlayout(expected);

    for (bool replace : {false, true}) {
        driver = {};
        driver.stopAt = expected.size() + 16;
        audio.beginRttl(customTone);
        while (driver.pcm.size() < driver.stopAt) {
            tick();
            assert(audio.isPlaying());
        }
        // Cancel or replace partway into the silence drain. Neither action
        // needs to wait for the blocked output, and old DMA is discarded.
        assert(!driver.queued.empty());
        const auto oldBytes = driver.pcm.size();
        if (replace) {
            audio.beginRttl(FAMILY_TONE);
            assert(amplifier && driver.installed && driver.queued.empty());
        }
        audio.stop();
        assert(!amplifier && !driver.installed && driver.queued.empty() && driver.pcm.size() == oldBytes);
    }

    driver = {};
    driver.available = 0;
    audio.beginRttl(FAMILY_TONE);
    assert(audio.isPlaying() && driver.pcm.empty());
    // Replace a busy ringtone, without submitting the old software tail.
    audio.beginRttl(customTone);
    play([&] { return audio.isPlaying(); });
    audio.stop();
    checkPlayout(expected);

    driver = {};
    driver.available = 0;
    audio.beginRttl(FAMILY_TONE);
    assert(audio.isPlaying());
    driver.available = dmaBytes;
    audio.readAloud("test");
    assert(!amplifier && !audio.isPlaying() && driver.pcm.size() == 4);
    audio.beginRttl(customTone);
    play([&] { return audio.isPlaying(); });
    audio.stop();
    assert(driver.pcm.size() == expected.size() + 4 + drainBytes &&
           std::equal(expected.begin(), expected.end(), driver.pcm.begin() + 4));

    driver = {};
    driver.available = 0;
    audio.beginRttl(FAMILY_TONE);
    assert(audio.isPlaying());
    audio.stop();
    assert(!audio.isPlaying() && !driver.installed && !amplifier && driver.pcm.empty());
    audio.beginRttl("invalid");
    assert(!audio.isPlaying() && !amplifier);
    driver.writeError = true;
    audio.beginRttl(customTone);
    assert(!audio.isPlaying());
    audio.stop();
    assert(!amplifier && !driver.installed && driver.pcm.empty());
    std::puts("Pager audio PCM, backpressure, cancellation, speech and idle scheduling passed");
}
