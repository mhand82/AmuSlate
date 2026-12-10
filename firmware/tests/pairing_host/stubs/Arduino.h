#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(__GLIBC__) && !__GLIBC_PREREQ(2, 38)
inline size_t strlcpy(char* destination, const char* source, size_t capacity) {
    const size_t length = strlen(source);
    if (capacity) {
        const size_t copied = length < capacity ? length : capacity - 1;
        memcpy(destination, source, copied);
        destination[copied] = '\0';
    }
    return length;
}
#endif
