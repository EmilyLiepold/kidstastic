#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
inline bool shortWrite = false, failRename = false;
struct FakeFile {
    std::vector<uint8_t> *bytes = nullptr;
    size_t cursor = 0;
    explicit operator bool() const { return bytes != nullptr; }
    size_t size() const { return bytes->size(); }
    size_t read(uint8_t *out, size_t len) {
        const auto n = std::min(len, size() - cursor);
        std::memcpy(out, bytes->data() + cursor, n);
        cursor += n;
        return n;
    }
    size_t write(const uint8_t *in, size_t len) {
        if (shortWrite && len)
            --len;
        bytes->assign(in, in + len);
        return len;
    }
    void flush() {}
    void close() { bytes = nullptr; }
};
struct FakeFS {
    std::map<std::string, std::vector<uint8_t>> files;
    FakeFile open(const char *name, const char *mode) {
        if (*mode == 'w') {
            auto &file = files[name];
            file.clear();
            return {&file};
        }
        const auto it = files.find(name);
        return it == files.end() ? FakeFile{} : FakeFile{&it->second};
    }
    bool rename(const char *from, const char *to) {
        if (failRename || !files.count(from))
            return false;
        auto record = files.extract(from);
        files[to] = std::move(record.mapped());
        return true;
    }
    bool remove(const char *name) { return files.erase(name) != 0; }
};
inline FakeFS historyFS;
#define FSCom historyFS
#define FILE_O_READ "r"
#define FILE_O_WRITE "w"
