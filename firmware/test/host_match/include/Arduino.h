#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// Only the three Arduino String operations used by the firmware match client.
class String : public std::string {
public:
    using std::string::string;
    bool reserve(size_t bytes) {
        std::string::reserve(bytes);
        return true;
    }
    bool concat(const char* suffix) {
        append(suffix);
        return true;
    }
};
