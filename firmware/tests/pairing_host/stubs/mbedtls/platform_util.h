#pragma once
#include <cstring>
inline void mbedtls_platform_zeroize(void* memory, size_t bytes) {
    memset(memory, 0, bytes);
}
