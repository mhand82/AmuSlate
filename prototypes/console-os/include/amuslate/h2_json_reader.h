#pragma once

#include <string_view>

namespace amuslate {

// ArduinoJson reader that keeps track of bytes after the parsed value.
struct H2JsonReader {
    std::string_view remaining;

    int read() {
        if (remaining.empty()) return -1;
        const auto byte = static_cast<unsigned char>(remaining.front());
        remaining.remove_prefix(1);
        return byte;
    }

    size_t readBytes(char* data, size_t length) {
        const auto count = remaining.copy(data, length);
        remaining.remove_prefix(count);
        return count;
    }

    bool atEnd() const {
        return remaining.find_first_not_of(" \t\r\n") == std::string_view::npos;
    }
};

}  // namespace amuslate
