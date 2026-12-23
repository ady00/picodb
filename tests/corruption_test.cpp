// Corruption tests: damage a known-good log in every way we can generate, and check that
// read_log never crashes, returns exactly the intact prefix, and classifies the stop correctly.
// Run under ASan (`make test MODE=asan`) so any out-of-bounds read is reported.

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>
#include "db/db.h"
#include "util/coding.h"
#include "util/crc32.h"
#include "wal/log_reader.h"
#include "wal/record.h"

using namespace std;

static const string kPath = "corruption_test.log";

static void put_file(const string& data) {
    ofstream out(kPath, ios::binary | ios::trunc);
    out.write(data.data(), data.size());
}

// wraps an arbitrary payload in a header with a CORRECT crc, so the payload parsing checks run
static string with_valid_crc(const string& payload) {
    string rec;
    write_32b(rec, crc32(payload));
    write_32b(rec, static_cast<uint32_t>(payload.size()));
    return rec + payload;
}

void run_corruption_tests() {
    // A known-good log with varied shapes: empty value, delete, spaces, empty key, a long value.
    vector<Record> recs = {
        {RecordType::Put, 1, "name", "alice"},
        {RecordType::Put, 2, "k", ""},
        {RecordType::Delete, 3, "name", ""},
        {RecordType::Put, 4, "msg", "hello  world"},
        {RecordType::Put, 5, "", ""},
        {RecordType::Put, 6, "big", string(300, 'x')},
    };
    string good;
    vector<size_t> bounds = {0};   // bounds[i] = byte offset where record i starts; last = file size
    for (const Record& r : recs) {
        good += encode_record(r);
        bounds.push_back(good.size());
    }
    const size_t n = recs.size();

    // 1. Truncate at EVERY length 0..size: every possible torn-write point.
    for (size_t len = 0; len <= good.size(); ++len) {
        put_file(good.substr(0, len));
        size_t valid = 0;
        LogEnd end;
        vector<Record> got = read_log(kPath, &valid, &end);

        size_t whole = 0;                                  // records fully inside the first `len` bytes
        while (whole < n && bounds[whole + 1] <= len) ++whole;
        assert(got.size() == whole);
        assert(valid == bounds[whole]);
        assert(end == (len == bounds[whole] ? LogEnd::Clean : LogEnd::TornTail));
    }

    // 2. Damage EVERY byte (one bit, then a whole byte). CRC32 catches every such error, so the
    //    damaged record and everything after it are rejected. Damage in the last record looks like
    //    a torn tail; anywhere earlier is mid-file corruption.
    for (uint8_t mask : {uint8_t{0x01}, uint8_t{0xFF}}) {
        for (size_t i = 0; i < good.size(); ++i) {
            string bad = good;
            bad[i] = static_cast<char>(static_cast<uint8_t>(bad[i]) ^ mask);
            put_file(bad);
            size_t valid = 0;
            LogEnd end;
            vector<Record> got = read_log(kPath, &valid, &end);

            size_t k = 0;                                  // index of the record containing byte i
            while (bounds[k + 1] <= i) ++k;
            assert(got.size() == k);
            assert(valid == bounds[k]);
            assert(end == (k == n - 1 ? LogEnd::TornTail : LogEnd::Corrupt));
        }
    }

    // 3. Garbage lengths behind a CORRECT crc (the parser's own bounds checks must catch them).
    {
        string pl;                                         // type, seq, klen = 0xFFFFFFFF, vlen
        pl.push_back(1);
        write_64b(pl, 1);
        write_32b(pl, 0xFFFFFFFFu);
        write_32b(pl, 0);
        LogEnd end;
        put_file(with_valid_crc(pl));
        assert(read_log(kPath, nullptr, &end).empty() && end == LogEnd::TornTail);

        put_file(with_valid_crc(pl) + encode_record(recs[0]));   // ...with a good record after it
        assert(read_log(kPath, nullptr, &end).empty() && end == LogEnd::Corrupt);

        string bad_type = encode_record(recs[0]).substr(8);      // valid CRC, but type byte 7
        bad_type[0] = 7;
        put_file(with_valid_crc(bad_type));
        assert(read_log(kPath, nullptr, &end).empty());

        string header;                                     // payload_len 0xFFFFFFFF, nothing behind it
        write_32b(header, 0);
        write_32b(header, 0xFFFFFFFFu);
        put_file(header);
        assert(read_log(kPath, nullptr, &end).empty() && end == LogEnd::TornTail);
    }

    // 4. Whole-file junk: all zeros, random bytes, and a zero-filled tail after good records
    //    (some filesystems leave zeros at the end of a file after a crash).
    {
        size_t valid = 0;
        LogEnd end;
        put_file(string(64, '\0'));
        assert(read_log(kPath, &valid, &end).empty() && valid == 0 && end == LogEnd::TornTail);

        mt19937 rng(12345);                                // fixed seed: the same bytes every run
        string noise(4096, '\0');
        for (char& c : noise) c = static_cast<char>(rng() & 0xFF);
        put_file(noise);
        read_log(kPath, &valid, &end);                     // must not crash or read out of bounds
        assert(valid <= noise.size());

        put_file(good + string(100, '\0'));
        assert(read_log(kPath, &valid, &end).size() == n);
        assert(valid == good.size() && end == LogEnd::TornTail);
    }

    // 5. DB::open policy: truncate a torn tail, refuse (and touch nothing) on mid-file corruption.
    {
        put_file(good.substr(0, good.size() - 3));         // torn last record
        {
            DB db;
            assert(db.open(kPath));
            assert(db.dropped_bytes() == good.size() - 3 - bounds[n - 1]);
            string v;
            assert(db.get("msg", v) == LookupStatus::Found && v == "hello  world");
            assert(db.get("big", v) == LookupStatus::NotFound);   // the torn write is gone
        }
        assert(filesystem::file_size(kPath) == bounds[n - 1]);

        put_file(good + string(100, '\0'));                // zero-filled tail
        {
            DB db;
            assert(db.open(kPath) && db.dropped_bytes() == 100);
        }
        assert(filesystem::file_size(kPath) == good.size());

        string bad = good;                                 // corrupt record #2 of 6
        bad[bounds[1] + 10] ^= 0x01;
        put_file(bad);
        {
            DB db;
            assert(!db.open(kPath));
            assert(db.error().find("corrupt") != string::npos);
        }
        assert(filesystem::file_size(kPath) == good.size()); // nothing was cut off
    }

    filesystem::remove(kPath);
}
