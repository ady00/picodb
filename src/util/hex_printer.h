#pragma once

#include <cstdio>
#include <string>

inline void print_hex(const std::string& s) {
    for (unsigned char c : s) std::printf("%02x ", c);  // unsigned char: no ffffff..
    std::printf("\n");
} 