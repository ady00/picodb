#include <cassert>
#include <iostream>
#include <string>
#include <vector>
#include "sstable/bloom.h"
#include "util/hash.h"

using namespace std;

void run_bloom_tests() {
    // size: 30 keys * 10 bits = 300 -> 38 bytes (304 bits) + k byte
    vector<uint32_t> small;
    for (int i = 0; i < 30; i++) small.push_back(fnv1a("k" + to_string(i)));
    string f = build_filter(small, kBloomBitsPerKey);
    assert(f.size() == 39);
    assert(f.back() == 7);
    assert(build_filter({}, kBloomBitsPerKey).size() == 8 + 1); // 64-bit minimum

    // no false negatives, ever
    const int n = 10000;
    vector<uint32_t> hashes;
    for (int i = 0; i < n; i++) hashes.push_back(fnv1a("key" + to_string(i)));
    string filter = build_filter(hashes, kBloomBitsPerKey);
    for (int i = 0; i < n; i++) assert(may_contain(filter, "key" + to_string(i)));

    // false positives: about 1% expected at 10 bits/key
    int fp = 0;
    for (int i = 0; i < n; i++) {
        if (may_contain(filter, "missing" + to_string(i))) fp++;
    }
    assert(fp < n * 2 / 100);
    cout << "bloom: " << fp << " false positives / " << n << " (" << fp * 100.0 / n << "%)" << endl;

    // unusable filters say "maybe" so nothing is skipped
    assert(may_contain("", "x"));
    assert(may_contain(string(8, '\0') + char(0), "x"));  // k = 0
    assert(may_contain(string(8, '\0') + char(99), "x")); // k too large
    assert(!may_contain(string(8, '\0') + char(7), "x")); // valid but empty filter: definitely not
}
