#pragma once
#include <cstddef>
#include <cstring>
inline void mbedtls_platform_zeroize(void *data, size_t len) { std::memset(data, 0, len); }
