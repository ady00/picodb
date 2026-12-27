#pragma once

#include <cstdint>
#include <string>
#include <vector>

// One bloom filter per .sst file
//   false -> definitely not (skip the table, no disk read)
//   true  -> maybe (do the normal index + block lookup)
// Encoded filter: bit array bytes | k (1 byte)
// shoutout Kirsch & Mitzenmacher - double hashing 

constexpr int kBloomBitsPerKey = 10; 

// uses fnv-1a.
std::string build_filter(const std::vector<uint32_t>& hashes, int bits_per_key);

bool may_contain(const std::string& filter, const std::string& key);
