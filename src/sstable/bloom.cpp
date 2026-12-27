#include "sstable/bloom.h"
#include "util/hash.h"

using namespace std;

string build_filter(const vector<uint32_t>& hashes, int bits_per_key) {
    // TODO
    // 1. num_bits = max(64, hashes.size() * bits_per_key), rounded up to whole bytes
    // 2. k = bits_per_key * 0.69 rounded (ln 2), clamped to 1..30
    // 3. for each h:
    //      delta = rotate h right by 17   (double hashing, Kirsch & Mitzenmacher)
    //      k times: set bit (h % num_bits) -> byte bit/8, bit bit%8; then h += delta
    // 4. append k as the last byte
    (void)hashes;
    (void)bits_per_key;
    return "";
}

bool may_contain(const string& filter, const string& key) {
    // TODO
    // 1. filter.size() < 2, or k > 30: return true (no usable filter, never skip)
    // 2. num_bits = (filter.size() - 1) * 8; k = last byte
    // 3. h = fnv1a(key), delta = rotate right 17 (Kirsch & Mitzenmacher double hashing)
    // 4. k times: if bit (h % num_bits) is 0, return false; h += delta
    // 5. return true
    (void)filter;
    (void)key;
    return true;
}
