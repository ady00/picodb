#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>
#include "sstable/compaction.h"

using namespace std;

static TableReader make(const string& path, const vector<pair<string, string>>& rows) {
    TableBuilder b;
    for (const auto& [k, v] : rows) {
        if (v == "DEL") {
            b.add(k, RecordType::Delete, "");
        } else {
            b.add(k, RecordType::Put, v);
        }
    }
    assert(b.finish(path));
    TableReader r;
    assert(r.open(path));
    return r;
}

// merges, writes the result, and returns it as "k=v;" / "k DEL;"
static string merged(const vector<const TableReader*>& in, bool drop, size_t& added) {
    TableBuilder out;
    assert(merge_tables(in, drop, out, added));
    assert(out.finish("compact_out.sst"));
    TableReader r;
    assert(r.open("compact_out.sst"));
    string s;
    assert(r.for_each([&](const string& k, RecordType t, const string& v) {
        if (t == RecordType::Put) {
            s += k + "=" + v + ";";
        } else {
            s += k + " DEL;";
        }
    }));
    return s;
}

void run_compaction_tests() {
    TableReader oldest = make("compact_1.sst", {{"a", "1"}, {"b", "1"}, {"c", "1"}, {"d", "1"}});
    TableReader middle = make("compact_2.sst", {{"b", "2"}, {"c", "DEL"}, {"e", "2"}});
    TableReader newest = make("compact_3.sst", {{"a", "3"}, {"e", "DEL"}, {"f", "3"}});
    vector<const TableReader*> in = {&newest, &middle, &oldest}; // newest first
    size_t added = 0;

    // newest version wins; tombstones dropped (safe: the oldest table is included)
    assert(merged(in, true, added) == "a=3;b=2;d=1;f=3;");
    assert(added == 4);

    // tombstones kept: needed when an older table outside the merge may hold the key
    assert(merged(in, false, added) == "a=3;b=2;c DEL;d=1;e DEL;f=3;");
    assert(added == 6);

    // everything deleted: nothing to write
    TableReader del_all = make("compact_4.sst", {{"a", "DEL"}});
    TableReader put_a = make("compact_5.sst", {{"a", "x"}});
    TableBuilder out;
    assert(merge_tables({&del_all, &put_a}, true, out, added));
    assert(added == 0);

    // a corrupt block in an input fails the merge
    string bad = "compact_5.sst";
    {
        FILE* f = fopen(bad.c_str(), "r+b");
        assert(f);
        fseek(f, 2, SEEK_SET);
        fputc(0x7f, f); // inside block 0: its crc no longer matches
        fclose(f);
    }
    TableBuilder out2;
    assert(!merge_tables({&put_a}, true, out2, added));

    for (int i = 1; i <= 5; i++) {
        filesystem::remove("compact_" + to_string(i) + ".sst");
    }
    filesystem::remove("compact_out.sst");
}
