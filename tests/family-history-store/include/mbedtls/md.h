#pragma once
#include <cstddef>
#include <cstdint>
enum { MBEDTLS_MD_SHA256 };
inline const int *mbedtls_md_info_from_type(int) {
    static int info;
    return &info;
}
// Deterministic keyed test double. The target links real mbedTLS HMAC-SHA256.
inline int mbedtls_md_hmac(const int *, const uint8_t *key, size_t keySize, const uint8_t *body, size_t bodySize, uint8_t *out) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < keySize; ++i)
        h = (h ^ key[i]) * 16777619u;
    for (size_t i = 0; i < bodySize; ++i)
        h = (h ^ body[i]) * 16777619u;
    for (unsigned i = 0; i < 32; ++i) {
        h = (h ^ i) * 16777619u;
        out[i] = h >> 24;
    }
    return 0;
}
