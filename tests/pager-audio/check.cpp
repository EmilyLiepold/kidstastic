#include "AudioThread.h"
#include "ClockedDma.h"
#include <algorithm>
#include <cassert>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
constexpr size_t descriptorBytes = 128 * 4;
constexpr size_t stockDmaBytes = 8 * descriptorBytes;
enum class Failure { None, Install, ForeignPort, Pin, Zero, ExtendedNoMemory, NoMemory, ForeignOnRetry };
struct Driver {
    size_t dmaBytes = stockDmaBytes, available = SIZE_MAX, limit = SIZE_MAX, calls = 0, stalls = 0, partials = 0;
    size_t drainBytes() const { return dmaBytes + descriptorBytes; }
    size_t payloadBytes = SIZE_MAX, stopAt = SIZE_MAX, failAt = SIZE_MAX, drainCalls = 0;
    bool installed = false, writeError = false;
    Failure failure = Failure::None;
    unsigned pinCalls = 0, zeroCalls = 0, uninstalls = 0, rateChanges = 0, ampEnables = 0, speechCalls = 0;
    int installRate = 0, installAttempts = 0;
    std::vector<uint8_t> pcm, played;
    std::deque<uint8_t> queued;
} driver;
uint32_t clockMs;
ClockedDma *clocked = nullptr;
bool amplifier = false;
bool systemTone = false;
constexpr char customTone[] = "Custom:d=16,o=5,b=127:g.,p,8c6,32a#4";
}

Print logger;
Print *audioLogger = &logger;
ExtensionIOXL9555 io;
void setCPUFast(bool) {}
void ExtensionIOXL9555::digitalWrite(int pin, int value)
{
    assert(pin == EXPANDS_AMP_EN);
    amplifier = value == HIGH;
    driver.ampEnables += amplifier;
}
int i2s_set_pin(int port, const i2s_pin_config_t *pins)
{
    assert(driver.installed && driver.failure != Failure::ForeignPort);
    assert(port == 1 && pins->mck_io_num == DAC_I2S_MCLK && pins->ws_io_num == DAC_I2S_WS);
    assert(pins->bck_io_num == DAC_I2S_BCK && pins->data_out_num == DAC_I2S_DOUT);
    ++driver.pinCalls;
    return driver.failure == Failure::Pin ? -1 : ESP_OK;
}
int i2s_set_sample_rates(int port, int rate)
{
    assert(port == 1 && driver.installed && driver.failure != Failure::ForeignPort && rate == 22050);
    ++driver.rateChanges;
    return ESP_OK;
}
int i2s_driver_install(int port, const i2s_config_t *cfg, int, void *)
{
    assert(port == 1 && cfg->dma_buf_count >= 8 && cfg->dma_buf_count <= 12 && cfg->dma_buf_len == 128);
    assert(cfg->mode == (I2S_MODE_MASTER | I2S_MODE_TX) && cfg->bits_per_sample == I2S_BITS_PER_SAMPLE_16BIT);
    assert(cfg->channel_format == I2S_CHANNEL_FMT_RIGHT_LEFT && cfg->communication_format == I2S_COMM_FORMAT_STAND_I2S);
    assert(cfg->tx_desc_auto_clear && !cfg->use_apll && !cfg->fixed_mclk && cfg->mclk_multiple == I2S_MCLK_MULTIPLE_256);
    ++driver.installAttempts;
    if (driver.failure == Failure::ForeignOnRetry) {
        if (driver.installAttempts == 1) {
            driver.installed = true; // A foreign owner acquires the port after NO_MEM.
            return ESP_ERR_NO_MEM;
        }
        return ESP_ERR_INVALID_STATE;
    }
    if (driver.failure == Failure::ForeignPort)
        return ESP_ERR_INVALID_STATE;
    if (driver.failure == Failure::NoMemory || (driver.failure == Failure::ExtendedNoMemory && cfg->dma_buf_count > 8))
        return ESP_ERR_NO_MEM;
    if (driver.failure == Failure::Install)
        return -1;
    assert(!driver.installed);
    driver.dmaBytes = cfg->dma_buf_count * descriptorBytes;
    driver.available = std::min(driver.available, driver.dmaBytes);
    if (clocked)
        clocked->install(cfg->dma_buf_count);
    driver.installRate = cfg->sample_rate;
    driver.installed = true;
    return ESP_OK;
}
int i2s_zero_dma_buffer(int port)
{
    assert(port == 1 && driver.installed && driver.failure != Failure::ForeignPort);
    ++driver.zeroCalls;
    if (driver.failure == Failure::Zero)
        return -1;
    if (clocked)
        clocked->clear();
    driver.queued.clear();
    return ESP_OK;
}
void i2s_driver_uninstall(int port)
{
    assert(port == 1 && driver.installed && driver.failure != Failure::ForeignPort);
    ++driver.uninstalls;
    driver.installed = false;
}
int i2s_write(int port, const void *data, size_t bytes, size_t *written, int wait)
{
    assert(port == 1 && driver.installed && bytes && wait == 0);
    ++driver.calls;
    driver.drainCalls += driver.pcm.size() >= driver.payloadBytes;
    if (driver.writeError || driver.pcm.size() >= driver.failAt) {
        *written = 0;
        return -1;
    }
    if (clocked) {
        *written = clocked->write(static_cast<const uint8_t *>(data), bytes);
        return ESP_OK;
    }
    *written = std::min({bytes, driver.available, driver.limit, driver.stopAt - driver.pcm.size(), driver.dmaBytes - driver.queued.size()});
    driver.stalls += !*written;
    driver.partials += *written && *written < bytes;
    const auto *src = static_cast<const uint8_t *>(data);
    driver.pcm.insert(driver.pcm.end(), src, src + *written);
    driver.queued.insert(driver.queued.end(), src, src + *written);
    driver.available -= *written;
    return ESP_OK;
}
// Run the pinned SAM C++ playback loop and mono conversion. Feed its C
// synthesizer callback every possible 8-bit level, including an incomplete block.
extern "C" {
void SetInput(char *) {}
void SetSpeed(unsigned char) {}
void SetPitch(unsigned char) {}
void SetMouth(unsigned char) {}
void SetThroat(unsigned char) {}
void EnableSingmode(int) {}
int TextToPhonemes(char *) { return 1; }
int SAMMain(void (*callback)(void *, unsigned char), void *context)
{
    ++driver.speechCalls;
    for (int frame = 0; frame < 1537; ++frame)
        callback(context, static_cast<uint8_t>(frame));
    return 1;
}
}

void tick(uint32_t ms = 25)
{
    const size_t elapsedBytes = 22050 * ms / 1000 * 4;
    clockMs += ms;
    const size_t bytes = std::min(elapsedBytes, driver.queued.size());
    driver.played.insert(driver.played.end(), driver.queued.begin(), driver.queued.begin() + bytes);
    driver.queued.erase(driver.queued.begin(), driver.queued.begin() + bytes);
    driver.available = std::min(driver.dmaBytes, driver.available + elapsedBytes);
}

extern uint32_t now;
unsigned speechYields = 0;
void yield()
{
    assert(++speechYields < 3000);
    tick(1);
    ++now;
}

void delay(unsigned long ms)
{
    assert(systemTone && ms == 10);
    tick(ms);
}

AudioThread *audioThread;
#include "system-tones.inc"
static constexpr char familyRingtone[] = FAMILY_TONE;
#include "../reminder/fixture.h"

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
    assert(driver.pcm.size() == expected.size() + driver.drainBytes() && driver.played.size() >= expected.size());
    assert(std::equal(expected.begin(), expected.end(), driver.pcm.begin()));
    assert(std::equal(expected.begin(), expected.end(), driver.played.begin()));
    assert(std::all_of(driver.pcm.begin() + expected.size(), driver.pcm.end(), [](uint8_t byte) { return byte == 0; }));
}

void testIncomingDuringDrain(size_t toneBytes)
{
    for (auto muteBeforeNewMessage : {true, false}) {
        ExternalNotificationModule notifications;
        driver = {};
        driver.stopAt = toneBytes + 16;
        now = UINT32_MAX - 500;
        scope = 17;
        mode = alerts::Mode::Sound;
        notifications.notifyFamilyMessage({100, 1}, false);
        for (unsigned i = 0; driver.pcm.size() < driver.stopAt; ++i) {
            tick(i2sPlaybackPollMs);
            now += i2sPlaybackPollMs;
            assert(i < 200 && notifications.runOnce() == i2sPlaybackPollMs);
        }
        assert(amplifier && driver.installed);
        const size_t submitted = driver.pcm.size();
        for (uint32_t id = 2; id < 22; ++id)
            notifications.notifyFamilyMessage({100, id}, false);
        // Rapid arrivals don't restart an in-progress chime or discard its DMA.
        assert(driver.pcm.size() == submitted && !driver.queued.empty());
        if (muteBeforeNewMessage) {
            channels.family.settings.module_settings.is_muted = true;
            notifications.familyReminderSettingsChanged();
            channels.family.settings.module_settings.is_muted = false;
            notifications.familyReminderSettingsChanged();
            assert(notifications.runOnce() == INT32_MAX && !amplifier && driver.queued.empty());
        } else {
            ++scope;
            notifications.familyReminderSettingsChanged();
            notifications.notifyFamilyMessage({100, 1}, false);
            assert(driver.queued.empty() && amplifier); // new key immediately owns playback
            mode = alerts::Mode::Off;
            notifications.familyReminderSettingsChanged();
            assert(notifications.runOnce() == INT32_MAX && !amplifier && !driver.installed);
        }
    }
}

void testFailedAcquisition(AudioThread &audio)
{
    for (auto failure : {Failure::Install, Failure::ForeignPort, Failure::Pin, Failure::Zero, Failure::NoMemory}) {
        driver = {};
        driver.failure = failure;
        driver.installed = failure == Failure::ForeignPort;
        amplifier = failure == Failure::ForeignPort; // codec is already in use
        if (driver.installed)
            driver.queued = {19, 21, 22, 23};
        const auto foreignQueue = driver.queued;
        const bool acquired = failure == Failure::Pin || failure == Failure::Zero;
        audio.beginRttl(customTone);
        assert(!audio.isPlaying() && amplifier == (failure == Failure::ForeignPort) && !driver.ampEnables && driver.calls == 0);
        audio.readAloud("test");
        assert(!driver.speechCalls && amplifier == (failure == Failure::ForeignPort) && !driver.ampEnables && driver.calls == 0);
        assert(driver.installed == (failure == Failure::ForeignPort));
        assert(driver.queued == foreignQueue);
        assert(driver.pinCalls == (acquired ? 2u : 0u) && driver.uninstalls == (acquired ? 2u : 0u));
        assert(driver.zeroCalls == (failure == Failure::Zero ? 2u : 0u));
        assert(driver.installAttempts == (failure == Failure::NoMemory ? 3 : 2));
        // Owner releases its port (or allocation recovers) and the next valid tune can use it normally.
        driver.installed = false;
        amplifier = false;
        driver.failure = Failure::None;
        audio.beginRttl(customTone);
        assert(driver.installed && audio.isPlaying() && amplifier);
        audio.stop();
    }
    const auto expected = reference(customTone).pcm;
    driver = {};
    driver.failure = Failure::ExtendedNoMemory;
    audio.beginRttl(customTone);
    assert(driver.installed && driver.installAttempts == 2 && driver.dmaBytes == stockDmaBytes);
    play([&] { return audio.isPlaying(); });
    audio.stop();
    checkPlayout(expected);
    driver = {};
    driver.failure = Failure::ForeignOnRetry;
    audio.beginRttl(customTone);
    assert(!audio.isPlaying() && !amplifier && driver.installed && driver.installAttempts == 2);
    assert(!driver.uninstalls && !driver.zeroCalls && !driver.pinCalls && !driver.calls);
    driver.installed = false;
}

void testCooperativeAudio(const std::vector<uint8_t> &expected)
{
    constexpr uint32_t loads[] = {0, 5, 23, 30, 0, 9, 24, 14, 6, 17, 29};
    for (const uint32_t forced : {0u, 23u, 30u, 47u, UINT32_MAX}) {
        unsigned gaps = 0, frames = 0, missing = 0, audibleGaps = 0, polls = 0, writes = 0;
        constexpr unsigned schedules = sizeof(loads) / sizeof(loads[0]);
        for (unsigned offset = 0; offset < schedules; ++offset) {
            driver = {};
            now = UINT32_MAX - 99;
            scope = 32;
            mode = alerts::Mode::Sound;
            ExternalNotificationModule notifications;
            ClockedDma dma(expected);
            clocked = &dma;
            notifications.notifyFamilyMessage({100, 1}, false);
            dma.advance(offset); // first service can also land at a different point in the DMA cycle
            now += offset;
            unsigned poll = 0;
            while (amplifier) {
                if (poll % 5 == 4)
                    notifications.notifyFamilyMessage({101, poll + 2}, false);
                int32_t delayMs = notifications.runOnce();
                ++polls;
                if (!amplifier)
                    break;
                assert(++poll < 300 && delayMs > 0 && delayMs < 100);
                uint32_t busyMs = forced == UINT32_MAX ? loads[(poll + offset) % schedules] : forced;
                dma.advance(delayMs + busyMs);
                now += delayMs + busyMs;
            }
            clocked = nullptr;
            const auto result = dma.result();
            writes += driver.calls;
            gaps += result.gaps;
            frames += result.gapFrames;
            missing += result.missing;
            audibleGaps += result.midNoteGaps;
        }
        std::printf("DMA load=%d, %u runs: %u gaps (%u inside voiced notes), %u empty frames, %u skipped/reordered, %u polls, "
                    "%u writes\n", forced == UINT32_MAX ? -1 : int(forced), schedules, gaps, audibleGaps, frames, missing, polls, writes);
        assert(!gaps && !missing && !frames);
    }
    for (bool viaMode : {false, true}) {
        driver = {};
        now = 0;
        mode = alerts::Mode::Sound;
        ClockedDma dma(expected);
        clocked = &dma;
        ExternalNotificationModule notifications;
        notifications.notifyFamilyMessage({100, 1}, false);
        for (unsigned i = 0; i < 11; ++i) {
            const auto wait = notifications.runOnce();
            assert(wait == i2sPlaybackPollMs);
            const auto elapsed = wait + loads[i];
            dma.advance(elapsed);
            now += elapsed;
            notifications.notifyFamilyMessage({100, i + 2}, false);
        }
        if (viaMode) {
            mode = alerts::Mode::Off;
            notifications.familyReminderSettingsChanged();
        } else {
            notifications.setMute(true);
        }
        const auto writes = driver.calls;
        assert(notifications.runOnce() == INT32_MAX && !amplifier && !driver.installed);
        notifications.notifyFamilyMessage({101, 23}, false);
        assert(notifications.runOnce() == INT32_MAX && driver.calls == writes);
        clocked = nullptr;
    }
}

void testSpeechPlayout(AudioThread &audio)
{
    driver = {};
    std::vector<uint8_t> expected;
    {
        ESP8266SAM sam;
        AudioOutputI2S stock(1, AudioOutputI2S::EXTERNAL_I2S);
        stock.SetMclk(false);
        stock.SetPinout(DAC_I2S_BCK, DAC_I2S_WS, DAC_I2S_DOUT, DAC_I2S_MCLK);
        stock.SetGain(0.2f);
        assert(sam.Say(&stock, "test"));
        expected = driver.pcm;
        assert(expected.size() == 1537 * 4);
    }
    driver = {};
    audio.readAloud("test");
    assert(driver.dmaBytes == stockDmaBytes);
    assert(amplifier && driver.installed && driver.played.size() < expected.size());
    auto &controller = concurrency::mainController;
    while (controller.poll() != INT32_MAX) {
        tick(10);
        now += 10;
    }
    checkPlayout(expected);
    assert(!controller.task->enabled && !amplifier && !driver.installed);

    for (auto timedOut : {false, true}) {
        driver = {};
        if (timedOut)
            driver.stopAt = 256 * 4;
        else
            driver.failAt = 256 * 4;
        now = UINT32_MAX - 40;
        speechYields = 0;
        audio.readAloud("test");
        assert(driver.pcm.size() == 256 * 4 && driver.speechCalls == 1);
        assert(!controller.task->enabled && !amplifier && !driver.installed);
        assert(timedOut ? speechYields == 100 : speechYields == 0);
    }
    std::puts("SAM mono sweep: 1537 identical stereo frames, deferred drain, error and stopped-clock recovery passed");
}

int main()
{
    AudioThread audio;
    assert(!concurrency::OSThread::registered);
    audioThread = &audio;
    testFailedAcquisition(audio);
    testSpeechPlayout(audio);
    testCooperativeAudio(reference(FAMILY_TONE).pcm);
    testIncomingDuringDrain(reference(FAMILY_TONE).pcm.size());
    for (const auto *tone : {FAMILY_TONE, static_cast<const char *>(customTone)}) {
        const auto stock = reference(tone);
        const auto batch = buffered(audio, tone, SIZE_MAX, stock.pcm.size());
        assert(stock.dmaBytes == stockDmaBytes && batch.dmaBytes == 11 * descriptorBytes);
        checkPlayout(stock.pcm);
        assert(stock.installRate == 44100 && stock.rateChanges == 1 && batch.installRate == 22050 && batch.rateChanges == 0);
        assert(batch.calls * 20 < stock.calls && batch.stalls);
        std::printf("%zu stereo frames: %zu stock driver writes, %zu batched PCM + %zu drain writes (%zu silent frames)\n",
                    stock.pcm.size() / 4, stock.calls, batch.calls - batch.drainCalls, batch.drainCalls, batch.drainBytes() / 4);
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
    driver.available = driver.dmaBytes;
    assert(driver.dmaBytes == 11 * descriptorBytes);
    audio.readAloud("test");
    assert(amplifier && !audio.isPlaying() && concurrency::mainController.task->enabled && driver.dmaBytes == stockDmaBytes);
    const size_t speechBytes = driver.pcm.size();
    const auto installs = driver.installAttempts;
    audio.beginRttl(customTone);
    assert(!concurrency::mainController.task->enabled && driver.dmaBytes == stockDmaBytes && driver.installAttempts == installs);
    play([&] { return audio.isPlaying(); });
    audio.stop();
    assert(driver.pcm.size() == expected.size() + speechBytes + driver.drainBytes() &&
           std::equal(expected.begin(), expected.end(), driver.pcm.begin() + speechBytes));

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
    // Exercise the synchronous stock notification caller as well as Family playback.
    driver = {};
    audioThread = &audio;
    systemTone = true;
    const ToneDuration keyclick{NOTE_B3, DURATION_1_16};
    playTonesRTTTL(&keyclick, 1);
    assert(!driver.played.empty() && !driver.installed && !amplifier && driver.dmaBytes == stockDmaBytes);
    driver.writeError = true;
    playTonesRTTTL(&keyclick, 1);
    assert(!driver.installed && !amplifier);
    systemTone = false;
    std::puts("Pager audio PCM, backpressure, cancellation, speech and idle scheduling passed");
}
