#pragma once
#include <string>
#include <cstdint>

inline void write_32b(std::string& dest, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        char current = value & 0xFF;
        value = value >> 8;
        dest.push_back(current);
    }
}
inline void write_64b(std::string& dest, uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        char current = value & 0xFF; // bottom byte
        value = value >> 8; // clear bottom byte, get next bottom
        dest.push_back(current);
    }
}

inline uint32_t read_32b(const char* value) {
    uint32_t result = 0;
    for (int i = 0; i < 4; ++i) {
        uint32_t current = static_cast<uint8_t>(*value);
        result = result | ((current) << (8 * i));
        ++value; // move to the next byte
    }
    return result;
}

inline uint64_t read_64b(const char* value) {
    uint64_t result = 0;
    for (int i = 0; i < 8; ++i) {
        uint64_t current = static_cast<uint8_t>(*value);
        result = result | ((current) << (8 * i));
        ++value; // move to the next byte
    }
    return result;
}

