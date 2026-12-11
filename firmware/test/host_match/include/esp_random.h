#pragma once

#include <cstdio>
#include <cstdlib>
#include <sys/random.h>

inline void esp_fill_random(void* buffer, size_t size) {
    if (getrandom(buffer, size, 0) != static_cast<ssize_t>(size)) std::abort();
}
