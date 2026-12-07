#include "graphics/PagerFamilyHomeStore.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <nvs.h>
#include <optional>
#include <string_view>
#include <vector>

namespace Home = graphics::PagerFamilyHomeStore;

using Blob = std::vector<uint8_t>;
static bool hasHomeNamespace;
static bool otherPreference = true;
static bool failRead;
static bool failWriteOpen;
static bool failSet;
static bool failCommit;
static bool failErase;
static bool failFullErase;
static bool openHandle;
static nvs_open_mode_t openMode;
static unsigned readOpens, reads, writeOpens, commits, fullErases, prefsRemovals;
static std::optional<Blob> storedBlob;
static std::optional<Blob> pendingBlob;
static bool pendingErase;

esp_err_t nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *handle)
{
    assert(std::string_view(name) == "pager-home" && !openHandle);
    if (mode == NVS_READONLY) {
        ++readOpens;
        if (!hasHomeNamespace)
            return ESP_ERR_NVS_NOT_FOUND;
    }
    if (mode == NVS_READWRITE) {
        ++writeOpens;
        if (failWriteOpen)
            return ESP_FAIL;
        hasHomeNamespace = true;
    }
    openMode = mode;
    openHandle = true;
    *handle = 1;
    return ESP_OK;
}

static void checkKey(nvs_handle_t handle, const char *key)
{
    assert(openHandle && handle == 1 && std::string_view(key) == "point");
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out, std::size_t *size)
{
    checkKey(handle, key);
    ++reads;
    if (failRead)
        return ESP_FAIL;
    if (!storedBlob)
        return ESP_ERR_NVS_NOT_FOUND;
    if (*size < storedBlob->size())
        return ESP_ERR_NVS_INVALID_LENGTH;
    *size = storedBlob->size();
    std::memcpy(out, storedBlob->data(), *size);
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, std::size_t size)
{
    checkKey(handle, key);
    assert(openMode == NVS_READWRITE);
    if (failSet)
        return ESP_FAIL;
    const auto *bytes = static_cast<const uint8_t *>(value);
    pendingBlob.emplace(bytes, bytes + size);
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char *key)
{
    checkKey(handle, key);
    assert(openMode == NVS_READWRITE);
    if (failErase)
        return ESP_FAIL;
    if (!storedBlob)
        return ESP_ERR_NVS_NOT_FOUND;
    pendingErase = true;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(openMode == NVS_READWRITE && openHandle && handle == 1);
    ++commits;
    if (failCommit)
        return ESP_FAIL;
    if (pendingErase)
        storedBlob.reset();
    else
        storedBlob = std::move(pendingBlob);
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    assert(openHandle && handle == 1);
    pendingErase = false;
    pendingBlob.reset();
    openHandle = false;
}

static esp_err_t nvs_flash_erase()
{
    assert(!openHandle);
    ++fullErases;
    if (failFullErase)
        return ESP_FAIL;
    storedBlob.reset();
    hasHomeNamespace = false;
    otherPreference = false;
    return ESP_OK;
}

#define LOG_INFO(...) ((void)0)
#define LOG_ERROR(...) ((void)0)

static struct {
    void lock() {}
    void unlock() {}
} fakeSpiLock;
static auto *spiLock = &fakeSpiLock;
static const struct {
    void clear() const {}
} *transmitHistory = nullptr;

namespace graphics::PagerFamilyHistoryStore
{
unsigned suspends = 0;
void suspendForFactoryReset() { ++suspends; }
}

static void rmDir(const char *path)
{
    assert(graphics::PagerFamilyHistoryStore::suspends == 1);
    assert(std::string_view(path) == "/prefs");
    ++prefsRemovals;
}

class NodeDB
{
  public:
    bool factoryReset(bool eraseBleBonds = false);
    bool saved = false;

  private:
    void installDefaultNodeDatabase() {}
    void installDefaultDeviceState() {}
    void installDefaultConfig(bool) {}
    void installDefaultModuleConfig() {}
    void installDefaultChannels() {}
    void saveToDisk() { saved = true; }
};

#include "factory-reset.inc"

static void expectRead(const Home::Coordinates &expected)
{
    Home::Coordinates actual{};
    assert(Home::read(actual));
    assert(actual.latitudeI == expected.latitudeI && actual.longitudeI == expected.longitudeI);
}

static void expectAbsent()
{
    Home::Coordinates actual{1, -1};
    assert(!Home::read(actual) && actual.latitudeI == 1 && actual.longitudeI == -1);
}

static void checkStore()
{
    expectAbsent();
    expectAbsent();
    assert(readOpens == 1 && reads == 0);
    assert(Home::clear() && readOpens == 2 && writeOpens == 0 && commits == 0);
    assert(!Home::write({900000001, 0}) && !Home::write({-900000001, 0}));
    assert(!Home::write({0, 1800000001}) && !Home::write({0, -1800000001}));
    assert(writeOpens == 0 && commits == 0);

    const Home::Coordinates zero{0, 0};
    assert(Home::write(zero) && storedBlob->size() == 12 && commits == 1);
    expectRead(zero);
    assert(reads == 0);
    const Home::Coordinates boundary{-900000000, 1800000000};
    assert(Home::write(boundary) && commits == 2);
    expectRead(boundary);

    failWriteOpen = true;
    assert(!Home::write(zero) && !Home::clear());
    failWriteOpen = false;
    failSet = true;
    assert(!Home::write(zero) && commits == 2);
    failSet = false;
    failCommit = true;
    assert(!Home::write(zero) && !Home::clear() && commits == 4);
    failCommit = false;
    failRead = true;
    expectAbsent();
    assert(reads == 1);
    failRead = false;
    expectRead(boundary);
    expectRead(boundary);
    assert(reads == 2);

    assert(Home::clear() && commits == 5);
    expectAbsent();
    assert(reads == 2);
    assert(Home::clear() && commits == 5 && otherPreference && fullErases == 0);
    assert(Home::write(zero));
    expectRead(zero);
}

static void checkCorruptAtStartup(std::string_view scenario)
{
    constexpr uint32_t format = 0x314d4f48;
    const Home::Coordinates coordinates{scenario == "corrupt-coordinate" ? 900000001 : 7, -19};
    hasHomeNamespace = true;
    storedBlob.emplace(sizeof(format) + sizeof(coordinates));
    std::memcpy(storedBlob->data(), &format, sizeof(format));
    std::memcpy(storedBlob->data() + sizeof(format), &coordinates, sizeof(coordinates));
    if (scenario == "corrupt-short")
        storedBlob->resize(8);
    else if (scenario == "corrupt-long")
        storedBlob->resize(13);
    else if (scenario == "corrupt-format")
        (*storedBlob)[0] ^= 0xff;

    expectAbsent();
    expectAbsent();
    assert(reads == 1);
    assert(Home::clear() && !storedBlob);
    expectAbsent();
    assert(reads == 1);
    assert(Home::write({0, 0}));
    expectRead({0, 0});
    assert(reads == 1);
}

static void checkReset(std::string_view scenario)
{
    const bool absent = scenario == "partial-empty";
    const bool full = scenario.substr(0, 4) == "full";
    const bool expectedSuccess = scenario != "partial-failure" && scenario != "full-failure";
    failErase = scenario == "partial-failure" || scenario == "full-fallback" || scenario == "full-failure";
    failFullErase = scenario == "full-failure";
    if (!absent)
        assert(Home::write({7, -19}));

    NodeDB node;
    assert(node.factoryReset(full) == expectedSuccess);
    assert(fullErases == (full ? 1u : 0u));
    assert(prefsRemovals == (full || expectedSuccess ? 1u : 0u));
    assert(graphics::PagerFamilyHistoryStore::suspends == prefsRemovals);
    assert(node.saved == (prefsRemovals == 1));
    assert(otherPreference == (!full || failFullErase));
    assert(storedBlob.has_value() == !expectedSuccess);
    if (absent)
        assert(writeOpens == 0 && commits == 0);
    expectAbsent();
    assert(!Home::write({7, -19}));
}

int main(int argc, char *argv[])
{
    assert(argc == 2);
    const std::string_view scenario = argv[1];
    if (scenario == "store")
        checkStore();
    else if (scenario.substr(0, 8) == "corrupt-")
        checkCorruptAtStartup(scenario);
    else
        checkReset(scenario);
    std::cout << "Home storage " << scenario << " passed\n";
}
