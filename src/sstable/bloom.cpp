#include "sstable/bloom.h"
#include <algorithm>
#include "util/hash.h"

using namespace std;

// Double hashing (Kirsch & Mitzenmacher): probe i is h + i*delta, so one hash gives all k
// positions. delta is h rotated right by 17 bits, a second, different-looking number.

// Bloom Filter code + design taken from LevelDB authors + Opus 5.6. 

static uint32_t delta_of(uint32_t h) {
    return (h >> 17) | (h << 15);
}

string build_filter(const vector<uint32_t>& hashes, int bits_per_key) {
    if (bits_per_key < 1) {
        bits_per_key = 1;
    }
    size_t num_bits = max<size_t>(64, hashes.size() * static_cast<size_t>(bits_per_key));
    size_t num_bytes = (num_bits + 7) / 8; // round up to whole bytes
    num_bits = num_bytes * 8;              // the reader only sees bytes, so use every bit

    int k = static_cast<int>(bits_per_key * 0.69 + 0.5); // best k = bits_per_key * ln 2
    k = clamp(k, 1, 30);

    string filter(num_bytes, '\0');
    for (uint32_t h : hashes) {
        uint32_t delta = delta_of(h);
        for (int i = 0; i < k; i++) {
            size_t bit = h % num_bits;
            filter[bit / 8] |= static_cast<char>(1 << (bit % 8));
            h += delta; 
        }
    }
    filter.push_back(static_cast<char>(k));
    return filter;
}

bool may_contain(const string& filter, const string& key) {
    if (filter.size() < 2) {
        return true; // no usable filter: never skip the table
    }
    int k = static_cast<unsigned char>(filter.back());
    if (k < 1 || k > 30) {
        return true; // not a setting we write: be safe
    }
    size_t num_bits = (filter.size() - 1) * 8;

    uint32_t h = fnv1a(key);
    uint32_t delta = delta_of(h);
    for (int i = 0; i < k; i++) {
        size_t bit = h % num_bits;
        unsigned char byte = static_cast<unsigned char>(filter[bit / 8]);
        if ((byte & (1 << (bit % 8))) == 0) {
            return false; // this bit was never set, so the key was never added
        }
        h += delta;
    }
    return true;
}
