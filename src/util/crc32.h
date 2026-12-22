#pragma once
#include <cstdint>
#include <string>
#include <cstddef>

uint32_t crc32(const char* data, size_t n);

inline uint32_t crc32(const std::string& s) {
    return crc32(&s[0], s.size());
}