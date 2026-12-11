#pragma once

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

constexpr auto FILE_READ = "rb";
constexpr auto FILE_WRITE = "wb";

class File {
    std::shared_ptr<FILE> file;
    std::filesystem::path path;
public:
    File(const std::filesystem::path& name, const char* mode)
        : file(std::fopen(name.c_str(), mode), [](FILE* f) { if (f) std::fclose(f); }), path(name) {}
    explicit operator bool() const { return file.get() != nullptr; }
    size_t size() const { return std::filesystem::file_size(path); }
    int read() { return std::fgetc(file.get()); }
    size_t readBytes(char* buffer, size_t count) { return std::fread(buffer, 1, count, file.get()); }
    size_t write(uint8_t byte) { return write(&byte, 1); }
    size_t write(const uint8_t* bytes, size_t count) { return std::fwrite(bytes, 1, count, file.get()); }
    void flush() { std::fflush(file.get()); }
    void close() { file.reset(); }
};

// The harness starts each process in the same disposable directory to exercise restarts.
class HostFilesystem {
    static std::filesystem::path local(const char* path) {
        return std::filesystem::path(path).relative_path();
    }
public:
    bool begin(bool format) { return !format; }
    bool exists(const char* path) { return std::filesystem::exists(local(path)); }
    bool mkdir(const char* path) { return std::filesystem::create_directory(local(path)); }
    File open(const char* path, const char* mode) { return File(local(path), mode); }
    bool remove(const char* path) { return std::filesystem::remove(local(path)); }
    bool rename(const char* from, const char* to) { return std::rename(local(from).c_str(), local(to).c_str()) == 0; }
};
inline HostFilesystem LittleFS;
