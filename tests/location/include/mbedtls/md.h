#pragma once

#include <cstddef>
#include <cstdint>

enum mbedtls_md_type_t { MBEDTLS_MD_SHA256 };
struct mbedtls_md_info_t {};
inline bool failHostDigest = false;

inline const mbedtls_md_info_t *mbedtls_md_info_from_type(mbedtls_md_type_t)
{
    static const mbedtls_md_info_t info;
    return &info;
}

// This checksum exercises the production HMAC inputs and comparison. It is never linked into firmware.
inline int mbedtls_md_hmac(const mbedtls_md_info_t *, const uint8_t *key, std::size_t keySize,
                           const uint8_t *input, std::size_t inputSize, uint8_t *digest)
{
    if (failHostDigest)
        return -1;
    uint64_t state = 14695981039346656037ULL;
    for (std::size_t i = 0; i < keySize; ++i)
        state = (state ^ key[i]) * 1099511628211ULL;
    for (std::size_t i = 0; i < inputSize; ++i)
        state = (state ^ input[i]) * 1099511628211ULL;
    for (std::size_t i = 0; i < 32; ++i) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        digest[i] = static_cast<uint8_t>(state);
    }
    return 0;
}
