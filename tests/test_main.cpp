#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include "util/coding.h"
#include "util/crc32.h"
#include "util/hash.h"
#include "wal/log_reader.h"
#include "wal/log_writer.h"
#include "wal/record.h"
#include "memtable/memtable.h"

using namespace std;

void run_corruption_tests(); // defined in tests/corruption_test.cpp
void run_sstable_tests();    // defined in tests/sstable_test.cpp
void run_db_tests();         // defined in tests/db_test.cpp
void run_oracle_tests();     // defined in tests/oracle_test.cpp
void run_bloom_tests();      // defined in tests/bloom_test.cpp
void run_compaction_tests(); // defined in tests/compaction_test.cpp
void run_iterator_tests();   // defined in tests/iterator_test.cpp

static string read_file(const string& path) {
    ifstream in(path, ios::binary);
    return string(istreambuf_iterator<char>(in), istreambuf_iterator<char>());
}

// overwrites `path` with exactly `data` (used to fake torn/corrupt logs)
static void write_file(const string& path, const string& data) {
    ofstream out(path, ios::binary | ios::trunc);
    out.write(data.data(), data.size());
}

int main() {
    // No "Assertion failed" message + the banner at the end = every test passed.

    // --- coding.h ---
    string buf;
    write_32b(buf, 0x11223344);
    assert(buf == string("\x44\x33\x22\x11", 4));   // exact bytes, little-endian
    assert(read_32b(buf.data()) == 0x11223344);
    buf.clear();
    write_32b(buf, 0xFFFFFFFFu);
    assert(read_32b(buf.data()) == 0xFFFFFFFFu);    // catches signed-char sign extension
    buf.clear();
    write_64b(buf, 0x0102030405060708ULL);
    assert(buf.size() == 8);
    assert(read_64b(buf.data()) == 0x0102030405060708ULL);
    buf.clear();
    write_64b(buf, UINT64_MAX);
    assert(read_64b(buf.data()) == UINT64_MAX);

    // --- crc32 ---
    assert(crc32("123456789", 9) == 0xCBF43926u);    // the standard check value
    assert(crc32("", 0) == 0u);
    assert(crc32(string("123456789")) == 0xCBF43926u);
    assert(crc32("\xFF", 1) == 0xFF000000u);
    assert(crc32("abc", 3) != crc32("abd", 3));

    // --- fnv1a (standard FNV-1a 32-bit test vectors; if these change, every filter on disk is wrong) ---
    assert(fnv1a("") == 0x811c9dc5u);
    assert(fnv1a("a") == 0xe40c292cu);
    assert(fnv1a("foobar") == 0xbf9cf968u);
    assert(fnv1a(string("foobar")) == fnv1a("foobarXYZ", 6));   // string and (ptr, len) agree

    // --- encode_record ---
    Record r1 = {RecordType::Put, 1, "name", "alice"};
    Record r2 = {RecordType::Delete, 2, "name", ""};
    string enc = encode_record(r1);
    assert(enc.size() == 34);
    assert(read_32b(enc.data() + 4) == 26);                       // payload_len
    assert(crc32(enc.data() + 8, 26) == read_32b(enc.data()));    // CRC covers the payload
    assert(encode_record(r2).size() == 29);
    assert(encode_record({RecordType::Put, 1, "", ""}).size() == 25);

    // --- LogWriter ---
    const string path = "test.log";
    filesystem::remove(path);                      // start clean; no-op if missing
    {
        LogWriter w(path);
        assert(w.ok());
        assert(w.append(r1));
        assert(w.append(r2));
    }                                              // w destroyed -> file closed (RAII)
    string expected = encode_record(r1) + encode_record(r2);
    assert(read_file(path).size() == 63);          // 34 + 29
    assert(read_file(path) == expected);

    Record r3 = {RecordType::Put, 3, "k", string("a\nb\0c", 5)};  // \n and \0 inside the value
    {
        LogWriter w(path);                         // reopen: must append, not overwrite
        assert(w.append(r3));
        expected += encode_record(r3);
    }
    assert(read_file(path) == expected);

    LogWriter bad("/no/such/dir/x.log");
    assert(!bad.ok());

    // --- read_log ---
    // 1. round trip: test.log now holds r1, r2, r3; every field comes back intact
    vector<Record> got = read_log(path);
    assert(got.size() == 3);
    assert(got[0].operation == RecordType::Put && got[0].seq == 1);
    assert(got[0].key == "name" && got[0].value == "alice");
    assert(got[1].operation == RecordType::Delete && got[1].seq == 2 && got[1].value.empty());
    assert(got[2].seq == 3 && got[2].value == r3.value);

    // 2. missing file = fresh database: zero records, no crash
    assert(read_log("does_not_exist.log").empty());

    // 3. torn tail: the last record is cut short (like `truncate -s -3`)
    write_file(path, expected.substr(0, expected.size() - 3));
    assert(read_log(path).size() == 2);

    // 4. corruption: flip one bit inside record 2's payload -> only record 1 survives
    string corrupt = expected;
    corrupt[34 + 10] ^= 0x01;                      // record 2 starts at byte 34
    write_file(path, corrupt);
    assert(read_log(path).size() == 1);

    // 5. TORN-TAIL truncation: valid_bytes marks where intact records end; cutting the file
    //    there lets a new append be read back (without the cut, it'd hide behind the torn bytes)
    write_file(path, expected.substr(0, expected.size() - 3));   // r1, r2, torn r3
    size_t valid = 0;
    assert(read_log(path, &valid).size() == 2);
    assert(valid == 63);                                         // 34 + 29: r1 + r2 exactly
    filesystem::resize_file(path, valid);
    {
        LogWriter w(path);
        assert(w.append({RecordType::Put, 3, "new", "value"}));
    }
    got = read_log(path, &valid);
    assert(got.size() == 3 && got[2].key == "new");
    assert(valid == read_file(path).size());                     // whole file is clean now

    filesystem::remove(path);

    // --- MemTable ---
    {
        MemTable m;
        string v;
        assert(m.get("a", v) == LookupStatus::NotFound);          // empty table

        m.put("a", "1");
        assert(m.get("a", v) == LookupStatus::Found && v == "1");

        m.put("a", "2");                                          // overwrite
        assert(m.get("a", v) == LookupStatus::Found && v == "2");

        m.del("a");                                               // tombstone, not erase
        assert(m.get("a", v) == LookupStatus::Deleted);

        m.put("a", "3");                                          // put after delete revives it
        assert(m.get("a", v) == LookupStatus::Found && v == "3");

        m.del("never_written");                                   // delete of an absent key still
        assert(m.get("never_written", v) == LookupStatus::Deleted); // leaves a tombstone

        assert(m.get("zzz", v) == LookupStatus::NotFound);        // never seen

        m.put("empty", "");                                       // empty value != deleted
        v = "sentinel";
        assert(m.get("empty", v) == LookupStatus::Found && v.empty());

        v = "unchanged";                                          // non-Found leaves value_out alone
        assert(m.get("zzz", v) == LookupStatus::NotFound && v == "unchanged");
    }

    // --- corruption (tests/corruption_test.cpp) ---
    run_corruption_tests();

    // --- bloom filter (tests/bloom_test.cpp) ---
    run_bloom_tests();

    // --- sstable (tests/sstable_test.cpp) ---
    run_sstable_tests();

    // --- iterators (tests/iterator_test.cpp) ---
    run_iterator_tests();

    // --- compaction merge (tests/compaction_test.cpp) ---
    run_compaction_tests();

    // --- DB with tables (tests/db_test.cpp) ---
    run_db_tests();

    // --- random ops vs std::map (tests/oracle_test.cpp) ---
    run_oracle_tests();

    cout << endl << "------ALL TESTS PASSED-----" << endl << endl;
}
