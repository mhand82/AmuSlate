#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>

constexpr const char* FILE_READ = "r";
constexpr const char* FILE_WRITE = "w";

class File {
public:
    File() = default;
    explicit File(std::string& contents, size_t* writeBudget = nullptr)
        : _contents(&contents), _writeBudget(writeBudget) {}

    explicit operator bool() const { return _contents != nullptr; }
    size_t size() const { return _contents->size(); }

    bool seek(size_t position) {
        if (position > size()) return false;
        _position = position;
        return true;
    }

    size_t read(uint8_t* buffer, size_t count) {
        count = std::min(count, size() - _position);
        memcpy(buffer, _contents->data() + _position, count);
        _position += count;
        return count;
    }

    size_t write(const uint8_t* buffer, size_t count) {
        const size_t accepted = std::min(count, *_writeBudget);
        *_writeBudget -= accepted;
        _contents->append(reinterpret_cast<const char*>(buffer), accepted);
        _writeError |= accepted != count;
        return accepted;
    }

    int getWriteError() const { return _writeError; }
    void close() { _contents = nullptr; }

private:
    std::string* _contents = nullptr;
    size_t* _writeBudget = nullptr;
    size_t _position = 0;
    bool _writeError = false;
};

struct FakeLittleFS {
    static constexpr size_t unlimited = std::numeric_limits<size_t>::max();
    std::map<std::string, std::string> files;
    std::string rejectRenameFrom;
    std::string rejectReadFrom;
    std::string rejectRemoval;
    size_t writeBudget = unlimited;
    bool formatRequested = false;

    bool begin(bool format) {
        formatRequested = format;
        return true;
    }

    bool exists(const char* path) const { return files.count(path) > 0; }
    bool mkdir(const char* path) { return files.emplace(path, "").second; }

    File open(const char* path, const char* mode) {
        if (mode[0] == 'w') {
            files[path].clear();
            return File(files[path], &writeBudget);
        }
        if (!exists(path) || rejectReadFrom == path) return File();
        return File(files[path]);
    }

    bool rename(const char* source, const char* target) {
        if (rejectRenameFrom == source || !exists(source)) return false;
        files[target] = std::move(files.at(source));
        files.erase(source);
        return true;
    }

    bool remove(const char* path) { return rejectRemoval != path && files.erase(path); }
    size_t totalBytes() const { return 65536; }
    size_t usedBytes() const { return 4096; }
};

inline FakeLittleFS LittleFS;
