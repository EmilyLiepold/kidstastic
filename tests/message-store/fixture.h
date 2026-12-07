#pragma once
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define LOG_ERROR(...) ((void)0)
#define LOG_INFO(...) ((void)0)
constexpr uint32_t NODENUM_BROADCAST = UINT32_MAX;
inline uint32_t nowMs = 5000;
inline uint32_t millis() { return nowMs; }
enum class RTCQuality { RTCQualityDevice };
inline uint32_t getValidTime(RTCQuality, bool) { return 0; }
struct Node { uint32_t getNodeNum() { return 77; } };
inline Node node, *nodeDB = &node;
struct Lock { void lock() {} void unlock() {} };
inline Lock lock, *spiLock = &lock;
namespace concurrency { struct LockGuard { explicit LockGuard(Lock *) {} }; }

inline std::vector<uint8_t> flashBytes;
struct File {
    size_t pos = 0;
    explicit operator bool() const { return true; }
    size_t readBytes(char *dst, size_t bytes) {
        bytes = std::min(bytes, flashBytes.size() - pos);
        std::copy_n(flashBytes.begin() + pos, bytes, dst);
        pos += bytes;
        return bytes;
    }
    void close() {}
};
struct SafeFile {
    explicit SafeFile(const char *, bool) { flashBytes.clear(); }
    void write(const uint8_t *src, size_t bytes) { flashBytes.insert(flashBytes.end(), src, src + bytes); }
    void close() {}
};
struct FS {
    void mkdir(const char *) {}
    bool exists(const char *) { return !flashBytes.empty(); }
    File open(const char *, int) { return {}; }
};
inline FS fs;
constexpr int FILE_O_READ = 0;
#if ENABLE_MESSAGE_PERSISTENCE
#define FSCom fs
#endif

inline void *poolAlloc(size_t n) {
    return std::getenv("PAGER_TEST_NO_POOL") ? nullptr : malloc(n);
}
