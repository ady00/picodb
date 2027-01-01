#include <cassert>
#include <filesystem>
#include <string>
#include <vector>
#include "db/db.h"
#include "sstable/table_reader.h"

using namespace std;

static const string kDir = "db_test_dir";
static const string kWal = kDir + "/db.log";
static const size_t kTinyFlush = 64; // flush every few writes

static int sst_files() {
    int n = 0;
    for (const auto& f : filesystem::directory_iterator(kDir)) {
        if (f.path().extension() == ".sst") n++;
    }
    return n;
}

void run_db_tests() {
    filesystem::remove_all(kDir);
    filesystem::create_directories(kDir);
    string v;

    // 1. writes spread over several tables + the memtable
    {
        DB db;
        assert(db.open(kWal, kTinyFlush));
        for (int i = 0; i < 50; ++i) {
            assert(db.put("k" + to_string(i), "v" + to_string(i)));
        }
        assert(db.table_count() >= 1 && db.table_count() < 4); // compaction keeps it bounded
        assert(sst_files() == static_cast<int>(db.table_count()));
        assert(filesystem::exists(kDir + "/MANIFEST"));

        for (int i = 0; i < 50; ++i) {
            assert(db.get("k" + to_string(i), v) == LookupStatus::Found && v == "v" + to_string(i));
        }
        assert(db.get("nope", v) == LookupStatus::NotFound);

        // newer data hides older data in earlier tables
        assert(db.put("k3", "new"));
        assert(db.del("k7"));
        for (int i = 0; i < 20; ++i) {
            assert(db.put("filler" + to_string(i), "x")); // push k3/k7 out to a table too
        }
        assert(db.get("k3", v) == LookupStatus::Found && v == "new");
        assert(db.get("k7", v) == LookupStatus::Deleted);
    }

    // 2. restart: tables come back from the MANIFEST, WAL tail from replay, seq continues
    uint64_t last_seq_before = 0;
    {
        DB db;
        assert(db.open(kWal, 1 << 20)); // big flush size: this put stays in the WAL so we can see its seq
        assert(db.table_count() == static_cast<size_t>(sst_files()));
        assert(db.get("k0", v) == LookupStatus::Found && v == "v0");
        assert(db.get("k49", v) == LookupStatus::Found && v == "v49");
        assert(db.get("k3", v) == LookupStatus::Found && v == "new");
        assert(db.get("k7", v) == LookupStatus::Deleted);

        assert(db.put("after_restart", "yes"));
        vector<Record> wal = db.dump();
        assert(!wal.empty());
        last_seq_before = wal.back().seq;
        assert(last_seq_before == 50 + 2 + 20 + 1); // 73 writes so far: seq never restarted at 1
    }

    // 3. a table listed in the MANIFEST that's damaged: refuse to open
    {
        string victim;
        for (const auto& f : filesystem::directory_iterator(kDir)) {
            if (f.path().extension() == ".sst") victim = f.path().string(); // compaction renamed things: pick any live table
        }
        assert(!victim.empty());
        filesystem::resize_file(victim, filesystem::file_size(victim) - 1);
        DB db;
        assert(!db.open(kWal, kTinyFlush));
        assert(db.error().find(filesystem::path(victim).filename().string()) != string::npos);
    }

    // 4. LOCK: a second DB on the same directory is refused until the first one closes
    filesystem::remove_all(kDir);
    filesystem::create_directories(kDir);
    {
        DB first;
        assert(first.open(kWal, kTinyFlush));
        DB second;
        assert(!second.open(kWal, kTinyFlush));
        assert(second.error().find("LOCK") != string::npos);
    }
    {
        DB again;
        assert(again.open(kWal, kTinyFlush)); // first was destroyed, so the lock is free
    }

    // 5. levels: enough flushes to cascade 0 -> 1 -> 2, every level stays under 4, data survives a restart
    filesystem::remove_all(kDir);
    filesystem::create_directories(kDir);
    {
        DB db;
        assert(db.open(kWal, kTinyFlush));
        for (int i = 0; i < 600; ++i) {
            assert(db.put("k" + to_string(i % 150), "v" + to_string(i)));
        }
        assert(db.level_count() >= 3);
        for (size_t level = 0; level < db.level_count(); level++) {
            assert(db.table_count(level) < 4);
        }
        assert(sst_files() == static_cast<int>(db.table_count())); // inputs were deleted
    }
    {
        DB db;
        assert(db.open(kWal, kTinyFlush));
        assert(db.level_count() >= 3); // levels come back from the MANIFEST
        for (int i = 450; i < 600; ++i) {
            assert(db.get("k" + to_string(i % 150), v) == LookupStatus::Found && v == "v" + to_string(i));
        }
    }

    filesystem::remove_all(kDir);
}
