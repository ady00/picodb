#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

// FNV-1a, 32-bit. Shoutout Fowler, Noll, and Vo et al. 
inline uint32_t fnv1a(const char* data, size_t n) {
    uint32_t h = 2166136261u; // FNV offset basis
    for (size_t i = 0; i < n; i++) {
        h ^= static_cast<unsigned char>(data[i]); 
        h *= 16777619u;                         
    }
    return h;
}

inline uint32_t fnv1a(std::string_view s) { // string helper
    return fnv1a(s.data(), s.size());
}
