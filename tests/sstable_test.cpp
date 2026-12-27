#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include "sstable/table_builder.h"
#include "sstable/table_reader.h"

using namespace std;

static const string kSst = "sstable_test.sst";

static string slurp(const string& path) {
    ifstream in(path, ios::binary);
    return string(istreambuf_iterator<char>(in), istreambuf_iterator<char>());
}

static void spit(const string& path, const string& data) {
    ofstream out(path, ios::binary | ios::trunc);
    out.write(data.data(), data.size());
}

static string key_for(int i) {
    string n = to_string(i);
    return "key" + string(5 - n.size(), '0') + n; // key00042: zero-padded so they sort numerically
}

void run_sstable_tests() {
    // 1. the 5-key example from the explainer: one small block
    {
        TableBuilder b;
        b.add("apple", RecordType::Put, "red");
        b.add("banana", RecordType::Put, "yellow");
        b.add("cherry", RecordType::Delete, "");
        b.add("date", RecordType::Put, "brown");
        b.add("fig", RecordType::Put, "purple");
        assert(b.finish(kSst));
        // entries + crc, index, filter (64-bit minimum = 8 bytes, k, crc), footer
        assert(slurp(kSst).size() == 89 + 4 + 27 + (8 + 1 + 4) + 40);

        TableReader r;
        assert(r.open(kSst));
        string v;
        assert(r.get("apple", v) == LookupStatus::Found && v == "red");
        assert(r.get("fig", v) == LookupStatus::Found && v == "purple");
        assert(r.get("cherry", v) == LookupStatus::Deleted);
        assert(r.get("aaa", v) == LookupStatus::NotFound);     // before the first key
        assert(r.get("coconut", v) == LookupStatus::NotFound); // between keys
        assert(r.get("zebra", v) == LookupStatus::NotFound);   // after the last key
    }

    // 2. many blocks: 3000 keys, every 7th deleted, values of varying length
    {
        TableBuilder b;
        for (int i = 0; i < 3000; ++i) {
            if (i % 7 == 0) {
                b.add(key_for(i), RecordType::Delete, "");
            } else {
                b.add(key_for(i), RecordType::Put, string(i % 50, 'v') + to_string(i));
            }
        }
        assert(b.finish(kSst));
        assert(slurp(kSst).size() > 3 * 4096); // really did make several blocks

        TableReader r;
        assert(r.open(kSst));
        string v;
        for (int i = 0; i < 3000; ++i) {
            LookupStatus s = r.get(key_for(i), v);
            if (i % 7 == 0) {
                assert(s == LookupStatus::Deleted);
            } else {
                assert(s == LookupStatus::Found && v == string(i % 50, 'v') + to_string(i));
            }
        }
        assert(r.get("key", v) == LookupStatus::NotFound);
        assert(r.get("key00042x", v) == LookupStatus::NotFound);
        assert(r.get("key99999", v) == LookupStatus::NotFound);

        // Stage 6 measurement: missing keys inside the key range skip almost every block read
        uint64_t before = r.blocks_read();
        for (int i = 0; i < 3000; ++i) {
            assert(r.get(key_for(i) + "x", v) == LookupStatus::NotFound);
        }
        uint64_t reads = r.blocks_read() - before;
        assert(reads < 3000 * 2 / 100); // about 1% expected; 3000 without the filter
        cout << "sstable: " << reads << " block reads for 3000 missing keys (filter skipped the rest)" << endl;
    }

    // 3. damage: open() rejects a bad footer/index; get() reports a bad block
    {
        string good = slurp(kSst);
        TableReader r;

        spit(kSst, good.substr(0, good.size() - 1)); // cut one byte: footer moves
        assert(!r.open(kSst));

        string bad = good;
        bad[bad.size() - 1] ^= 0x01; // magic
        spit(kSst, bad);
        assert(!r.open(kSst));

        assert(!r.open("no_such_file.sst"));
        spit(kSst, "tiny");
        assert(!r.open(kSst));

        bad = good;
        bad[bad.size() - TableBuilder::kFooterSize - 6] ^= 0x01; // inside the filter bits
        spit(kSst, bad);
        assert(!r.open(kSst)); // filter crc catches it

        bad = good;
        bad[10] ^= 0x01; // inside block 0
        spit(kSst, bad);
        assert(r.open(kSst)); // footer and index are fine
        string v;
        assert(r.get(key_for(1), v) == LookupStatus::Corrupt);
        assert(r.get(key_for(2999), v) == LookupStatus::Found); // other blocks unaffected
    }

    // 4. for_each visits every entry in key order (what sst_dump prints)
    {
        TableBuilder b;
        b.add("a", RecordType::Put, "1");
        b.add("b", RecordType::Delete, "");
        b.add("c", RecordType::Put, "3");
        assert(b.finish(kSst));
        TableReader r;
        assert(r.open(kSst));
        string seen;
        assert(r.for_each([&](const string& k, RecordType t, const string& v) {
            if (t == RecordType::Put) {
                seen += "PUT " + k + "=" + v + ";";
            } else {
                seen += "DEL " + k + ";";
            }
        }));
        assert(seen == "PUT a=1;DEL b;PUT c=3;");
        assert(r.index().size() == 1 && r.index()[0].last_key == "c");
    }

    filesystem::remove(kSst);
}
