#include <cassert>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "db/memtable_iterator.h"
#include "db/merging_iterator.h"
#include "db/table_iterator.h"
#include "memtable/memtable.h"
#include "sstable/table_builder.h"

using namespace std;

static string key_for(int i) {
    string n = to_string(i);
    return "key" + string(5 - n.size(), '0') + n; // same keys as sstable_test
}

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

// walks from `start` to the end: "k=v;" for puts, "k DEL;" for tombstones
static string walk(Iterator& it, const string& start) {
    string s;
    for (it.seek(start); it.valid(); it.next()) {
        if (it.type() == RecordType::Put) {
            s += it.key() + "=" + it.value() + ";";
        } else {
            s += it.key() + " DEL;";
        }
    }
    return s;
}

void run_iterator_tests() {
    // 1. MemTableIterator: seek before, on, between and after keys
    {
        MemTable m;
        m.put("b", "1");
        m.del("d");
        m.put("f", "3");
        MemTableIterator it(m.entries());
        it.seek("a");
        assert(it.valid() && it.key() == "b");  // before the first key
        it.seek("b");
        assert(it.valid() && it.key() == "b");  // exactly on a key
        it.seek("c");
        assert(it.valid() && it.key() == "d" && it.type() == RecordType::Delete); // between keys
        it.seek("g");
        assert(!it.valid());                    // after the last key
        assert(walk(it, "") == "b=1;d DEL;f=3;");
    }

    // 2. TableIterator on a 3000-key table spread over many blocks
    {
        const string path = "iter_test.sst";
        TableBuilder b;
        for (int i = 0; i < 3000; ++i) {
            if (i % 7 == 0) {
                b.add(key_for(i), RecordType::Delete, "");
            } else {
                b.add(key_for(i), RecordType::Put, string(i % 50, 'v') + to_string(i));
            }
        }
        assert(b.finish(path));
        TableReader table;
        assert(table.open(path));
        assert(table.index().size() > 3); // the walk really crosses block boundaries

        vector<TableReader::Row> all;
        assert(table.read_all(all));

        // a full walk matches read_all exactly
        TableIterator it(table);
        size_t n = 0;
        for (it.seek(""); it.valid(); it.next()) {
            assert(n < all.size());
            assert(it.key() == all[n].key && it.type() == all[n].type && it.value() == all[n].value);
            n++;
        }
        assert(n == all.size() && it.ok());

        // seek to every key (and step once, which sometimes crosses a block) and every gap
        for (int i = 0; i < 3000; ++i) {
            it.seek(key_for(i));
            assert(it.valid() && it.key() == key_for(i));
            it.next();
            if (i + 1 < 3000) {
                assert(it.valid() && it.key() == key_for(i + 1));
            } else {
                assert(!it.valid());
            }

            it.seek(key_for(i) + "x"); // between key i and key i + 1
            if (i + 1 < 3000) {
                assert(it.valid() && it.key() == key_for(i + 1));
            } else {
                assert(!it.valid());
            }
        }
        it.seek("zzz");
        assert(!it.valid());

        filesystem::remove(path);
    }

    // 3. MergingIterator on compaction_test's three tables (tombstones kept)
    {
        TableReader oldest = make("iter_1.sst", {{"a", "1"}, {"b", "1"}, {"c", "1"}, {"d", "1"}});
        TableReader middle = make("iter_2.sst", {{"b", "2"}, {"c", "DEL"}, {"e", "2"}});
        TableReader newest = make("iter_3.sst", {{"a", "3"}, {"e", "DEL"}, {"f", "3"}});

        vector<unique_ptr<Iterator>> kids;
        kids.push_back(make_unique<TableIterator>(newest)); // newest first
        kids.push_back(make_unique<TableIterator>(middle));
        kids.push_back(make_unique<TableIterator>(oldest));
        MergingIterator it(std::move(kids));
        assert(walk(it, "") == "a=3;b=2;c DEL;d=1;e DEL;f=3;"); // same as merge_tables with tombstones kept
        assert(walk(it, "bb") == "c DEL;d=1;e DEL;f=3;");      // seek into the middle
        assert(walk(it, "g") == "");

        // a memtable child in front (newest of all) overrides every table
        MemTable m;
        m.put("c", "7");
        vector<unique_ptr<Iterator>> kids2;
        kids2.push_back(make_unique<MemTableIterator>(m.entries()));
        kids2.push_back(make_unique<TableIterator>(newest));
        kids2.push_back(make_unique<TableIterator>(middle));
        kids2.push_back(make_unique<TableIterator>(oldest));
        MergingIterator it2(std::move(kids2));
        assert(walk(it2, "") == "a=3;b=2;c=7;d=1;e DEL;f=3;");

        MergingIterator empty({});
        empty.seek("");
        assert(!empty.valid());

        for (int i = 1; i <= 3; i++) {
            filesystem::remove("iter_" + to_string(i) + ".sst");
        }
    }
}
