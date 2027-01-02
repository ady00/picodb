#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include "db/db.h"

using namespace std;

// Random ops against DB and a std::map ("the oracle"); every answer must match.
// Replay a failure with:  PICODB_SEED=<seed> make test

static const string kDir = "oracle_test_dir";
static const string kWal = kDir + "/db.log";
static const int kOps = 10000;
static const int kKeys = 200;
static const size_t kFlush = 512; // tiny: data spreads over many tables

static uint64_t seed;
static int op;

// like assert, but says which seed and op failed so the run can be replayed
#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            cerr << "ORACLE FAILED: " #cond " at op " << op                     \
                 << " (replay: PICODB_SEED=" << seed << " make test)" << endl;  \
            abort();                                                            \
        }                                                                       \
    } while (0)

// DB must agree with the oracle: present -> Found with the same value, absent -> Deleted or NotFound
static void check_key(const DB& db, const map<string, string>& oracle, const string& key) {
    string v;
    LookupStatus status = db.get(key, v);
    auto it = oracle.find(key);
    if (it != oracle.end()) {
        CHECK(status == LookupStatus::Found);
        CHECK(v == it->second);
    } else {
        CHECK(status == LookupStatus::Deleted || status == LookupStatus::NotFound);
    }
}

void run_oracle_tests() {
    seed = random_device{}();
    if (const char* s = getenv("PICODB_SEED")) seed = strtoull(s, nullptr, 10);
    mt19937_64 rng(seed);
    auto roll = [&](int n) { return static_cast<int>(rng() % n); }; // 0..n-1

    filesystem::remove_all(kDir);
    filesystem::create_directories(kDir);

    map<string, string> oracle;
    optional<DB> db;
    db.emplace();
    CHECK(db->open(kWal, kFlush));
    int reopens = 0;

    for (op = 0; op < kOps; ++op) {
        string key = "k" + to_string(roll(kKeys));
        int r = roll(100);
        if (r < 45) {
            string value(roll(20), 'a' + roll(26)); // length 0..19, so empty values get tested too
            CHECK(db->put(key, value));
            oracle[key] = value;
        } else if (r < 65) {
            CHECK(db->del(key));
            oracle.erase(key);
        } else if (r < 95) {
            check_key(*db, oracle, key);
        } else if (r < 99) {
            // SCAN a random range; the map's answer is lower_bound(a) up to upper_bound(b)
            string a = "k" + to_string(roll(kKeys));
            string b = "k" + to_string(roll(kKeys));
            if (b < a) swap(a, b);
            vector<pair<string, string>> got;
            CHECK(db->scan(a, b, got));
            vector<pair<string, string>> want(oracle.lower_bound(a), oracle.upper_bound(b));
            CHECK(got == want);
        } else {
            db.reset(); // destructor runs: files closed, lock released
            db.emplace();
            CHECK(db->open(kWal, kFlush));
            reopens++;
        }
        for (size_t level = 0; level < db->level_count(); level++) {
            CHECK(db->table_count(level) < 4); // a level compacts at 4 tables (DB::kCompactTrigger)
        }
    }

    // final sweep: every key, plus one never written, after one last restart
    db.reset();
    db.emplace();
    CHECK(db->open(kWal, kFlush));
    for (int i = 0; i < kKeys; ++i) check_key(*db, oracle, "k" + to_string(i));
    check_key(*db, oracle, "never_written");

    cout << "oracle: " << kOps << " ops, " << reopens << " restarts, tables per level:";
    for (size_t level = 0; level < db->level_count(); level++) cout << " " << db->table_count(level);
    cout << ", seed " << seed << endl;
    db.reset();
    filesystem::remove_all(kDir);
}
