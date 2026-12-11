#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// Arduino string and stream operations used by the pinned transport and match client.
class String : public std::string {
public:
    using std::string::string;
    using std::string::append;
    String& append(const char* value) {
        std::string::append(value);
        return *this;
    }
    bool endsWith(const char* suffix) const {
        const size_t count = std::strlen(suffix);
        return size() >= count && compare(size() - count, count, suffix) == 0;
    }
    void remove(size_t offset) { erase(offset); }
    bool concat(const char* bytes, unsigned count) {
        append(bytes, count);
        return true;
    }
    bool reserve(size_t bytes) {
        std::string::reserve(bytes);
        return true;
    }
    bool concat(const char* suffix) {
        append(suffix);
        return true;
    }
};

class Stream {
public:
    virtual ~Stream() = default;
    virtual size_t write(uint8_t byte) = 0;
    virtual size_t write(const uint8_t* bytes, size_t count) = 0;
    virtual int available() = 0;
    virtual int read() = 0;
    virtual int peek() = 0;
    virtual void flush() = 0;
};
