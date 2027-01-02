#include "db/db.h"
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/file.h>
#include <system_error>
#include <unistd.h>
#include "db/memtable_iterator.h"
#include "db/merging_iterator.h"
#include "db/table_iterator.h"
#include "sstable/compaction.h"
#include "sstable/table_builder.h"
#include "util/file.h"
#include "wal/log_reader.h"

using namespace std;

// MANIFEST format (text):   next_file 9 / last_seq 120 / table 0 000007.sst / table 1 000005.sst
// "table <level> <file>", listed level by level, oldest first within a level.
// A missing MANIFEST means a fresh database.

static bool read_manifest(const string& path, uint64_t& next_file, uint64_t& last_seq,
                          vector<pair<size_t, string>>& tables) {
    if (!filesystem::exists(path)) {
        return true;
    }
    ifstream in(path);
    string word;
    while (in >> word) {
        if (word == "next_file") {
            in >> next_file;
        } else if (word == "last_seq") {
            in >> last_seq;
        } else if (word == "table") {
            size_t level = 0;
            string name;
            in >> level >> name;
            tables.push_back({level, name});
        } else {
            return false;
        }
    }
    return in.eof(); // stopped at the end?
}

bool DB::open(const string& wal_path, size_t flush_bytes) {
    wal_path_ = wal_path;
    flush_bytes_ = flush_bytes;

    // One process per directory
    lock_fd_ = ::open(file_path("LOCK").c_str(), O_RDWR | O_CREAT, 0644);
    if (lock_fd_ < 0 || ::flock(lock_fd_, LOCK_EX | LOCK_NB) != 0) {
        error_ = "unable to lock " + file_path("LOCK") + " (is another picodb using this directory?)";
        return false;
    }

    // load the tables listed in the MANIFEST
    uint64_t last_seq = 0;
    vector<pair<size_t, string>> table_names;
    if (!read_manifest(file_path("MANIFEST"), next_file_, last_seq, table_names)) {
        error_ = "MANIFEST is unreadable";
        return false;
    }
    for (const auto& [level, name] : table_names) {
        TableReader t;
        if (!t.open(file_path(name))) {
            error_ = "table " + name + " is missing or corrupt";
            return false;
        }
        if (levels_.size() <= level) {
            levels_.resize(level + 1);
        }
        levels_[level].push_back(t);
    }

    // read the log to handle torn-tail
    size_t valid_bytes = 0;
    LogEnd log_end = LogEnd::Clean;
    vector<Record> initial_records = read_log(wal_path_, &valid_bytes, &log_end); // replay this for validity as well.

    // CORRUPTION POLICY: torn tail vs corrupted data checker
    if (log_end == LogEnd::Corrupt) {
        error_ = "WAL corrupt at byte " + to_string(valid_bytes) +
                 " (intact records follow it); refusing to open, nothing was truncated";
        return false;
    }

    for (auto& record : initial_records) {
        if (record.operation == RecordType::Put) {
            mem_.put(record.key, record.value);
        } else if (record.operation == RecordType::Delete) {
            mem_.del(record.key);
        }
    }

    error_code ec; // provide error code 
    if (filesystem::exists(wal_path_) && filesystem::file_size(wal_path_) > valid_bytes) {
        dropped_bytes_ = filesystem::file_size(wal_path_) - valid_bytes; // main prints this
        filesystem::resize_file(wal_path_, valid_bytes, ec);
        if (ec) {
            error_ = "unable to truncate WAL: " + ec.message();
            return false;
        }
    }

    writer_.emplace(wal_path_);
    if (!writer_->ok()) {
        error_ = "unable to open WAL";
        return false;
    }

    next_seq_ = initial_records.empty() ? 1 : initial_records.back().seq + 1;
    if (last_seq + 1 > next_seq_) {
        next_seq_ = last_seq + 1; // the WAL was emptied by a flush; continue from the MANIFEST
    }
    return true;
}

DB::~DB() {
    if (lock_fd_ >= 0) ::close(lock_fd_);
}

// getters
const string& DB::error() const { return error_; }
size_t DB::dropped_bytes() const { return dropped_bytes_; }
size_t DB::level_count() const { return levels_.size(); }

size_t DB::table_count(size_t level) const {
    if (level >= levels_.size()) {
        return 0;
    }
    return levels_[level].size();
}

size_t DB::table_count() const {
    size_t n = 0;
    for (const auto& level : levels_) {
        n += level.size();
    }
    return n;
}

string DB::file_path(const string& name) const {
    return (filesystem::path(wal_path_).parent_path() / name).string();
}

bool DB::put(const string& key, const string& value) { return append(RecordType::Put, key, value); }
bool DB::del(const string& key) { return append(RecordType::Delete, key, ""); }

bool DB::append(RecordType op, const string& key, const string& value) {
    if (!writer_) return false;

    Record r;
    r.operation = op;
    r.key = key;
    r.value = value;
    r.seq = next_seq_;
    next_seq_++;

    if (!writer_->append(r)) return false;
    if (op == RecordType::Put) mem_.put(key, value);
    else if (op == RecordType::Delete) mem_.del(key);

    if (mem_.approximate_bytes() >= flush_bytes_) {
        if (!flush()) return false;
    }

    return true; 
}

// table on disk -> MANIFEST -> empty the WAL.
bool DB::flush() {
    string name = to_string(next_file_);
    if (name.size() < 6) {
        name = string(6 - name.size(), '0') + name;
    }
    name += ".sst";

    TableBuilder builder;
    for (const auto& [key, entry] : mem_.entries()) {
        if (entry.isDeleted) {
            builder.add(key, RecordType::Delete, "");
        } else {
            builder.add(key, RecordType::Put, entry.val);
        }
    }
    if (!builder.finish(file_path(name))) {
        error_ = "unable to write " + name;
        return false;
    }

    TableReader table;
    if (!table.open(file_path(name))) {
        error_ = "unable to read back " + name;
        return false;
    }
    if (levels_.empty()) {
        levels_.emplace_back();
    }
    levels_[0].push_back(table);
    next_file_++;

    if (!write_manifest()) { // confirm SST shows up for future
        error_ = "unable to write MANIFEST";
        return false;
    }

    // everything in the WAL is now in a table. empty it
    writer_.reset();
    error_code ec;
    filesystem::resize_file(wal_path_, 0, ec);
    if (ec) {
        error_ = "unable to empty WAL: " + ec.message();
        return false;
    }
    writer_.emplace(wal_path_); // its constructor fsyncs, making the truncation durable
    if (!writer_->ok()) {
        error_ = "unable to reopen WAL";
        return false;
    }

    mem_ = MemTable{}; // new memtable

    return compact_levels();
}

static string table_name(uint64_t n) {
    string name = to_string(n);
    if (name.size() < 6) {
        name = string(6 - name.size(), '0') + name;
    }
    return name + ".sst";
}

// leveled compaction a la RocksDB (also better for space/preventing bottleneck pushes)
// levels_ can grow inside the loop, so the size is re-read every pass.
bool DB::compact_levels() {
    for (int level = 0; level < levels_.size(); level++) {
        if (levels_[level].size() >= kCompactTrigger && !compact(level)) {
            return false;
        }
    }
    return true;
}

// Crash-safe order: new table on disk -> MANIFEST -> delete inputs.
bool DB::compact(size_t level) {
    vector<const TableReader*> inputs;
    for (size_t i = levels_[level].size(); i > 0; --i) {
        inputs.push_back(&levels_[level][i - 1]); // newest first
    }

    // Tombstones may be dropped only if nothing older exists. Everything in deeper
    // levels (including tables already in level + 1) is older, so they must all be empty.
    bool drop_tombstones = true;
    for (size_t deeper = level + 1; deeper < levels_.size(); deeper++) {
        if (!levels_[deeper].empty()) {
            drop_tombstones = false;
        }
    }

    TableBuilder builder;
    size_t added = 0;
    if (!merge_tables(inputs, drop_tombstones, builder, added)) {
        error_ = "compaction: corrupt input table";
        return false;
    }

    vector<TableReader> merged;
    if (added > 0) {
        string name = table_name(next_file_);
        if (!builder.finish(file_path(name))) {
            error_ = "compaction: unable to write " + name;
            return false;
        }
        TableReader table;
        if (!table.open(file_path(name))) {
            error_ = "compaction: unable to read back " + name;
            return false;
        }
        merged.push_back(table);
        next_file_++;
    }

    vector<string> old_paths;
    for (const TableReader& t : levels_[level]) {
        old_paths.push_back(t.path());
    }
    levels_[level].clear(); // `inputs` now points at destroyed readers; don't use it past here
    if (!merged.empty()) {
        if (levels_.size() == level + 1) {
            levels_.emplace_back();
        }
        levels_[level + 1].push_back(merged[0]);
    }

    if (!write_manifest()) {
        error_ = "compaction: unable to write MANIFEST";
        return false;
    }

    for (const string& path : old_paths) {
        error_code ec;
        filesystem::remove(path, ec);
    }
    return true;
}

// Write MANIFEST.tmp. fsync. then rename old MANIFEST
bool DB::write_manifest() {
    string text = "next_file " + to_string(next_file_) + "\n";
    text += "last_seq " + to_string(next_seq_ - 1) + "\n";
    for (size_t level = 0; level < levels_.size(); level++) {
        for (const TableReader& t : levels_[level]) {
            text += "table " + to_string(level) + " " + filesystem::path(t.path()).filename().string() + "\n";
        } // add level of each table to the MANIFEST
    }

    string final_path = file_path("MANIFEST");
    string tmp_path = final_path + ".tmp";
    int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644); // :: needed: DB has its own open()
    if (fd < 0) {
        return false;
    }
    bool ok = write_all(fd, text.data(), text.size()) && sync_to_disk(fd);
    ::close(fd);
    if (!ok) {
        return false;
    }
    if (::rename(tmp_path.c_str(), final_path.c_str()) != 0) {
        return false;
    }
    return sync_dir(final_path);
}

// Newest data wins
// memtable first THEN tables from newest to oldest: level 0 newest -> oldest, then level 1, ...
LookupStatus DB::get(const string& key, string& value_out) const {
    LookupStatus status = mem_.get(key, value_out);
    if (status != LookupStatus::NotFound) {
        return status;
    }
    for (const auto& level : levels_) {
        for (size_t i = level.size(); i > 0; --i) { // reverse order
            status = level[i - 1].get(key, value_out);
            if (status != LookupStatus::NotFound) {
                return status;
            }
        }
    }
    return LookupStatus::NotFound;
}

// One iterator per source, in the same newest-to-oldest order as get(), merged into one stream.
bool DB::scan(const string& start, const string& end, vector<pair<string, string>>& out) const {
    vector<unique_ptr<Iterator>> children;
    children.push_back(make_unique<MemTableIterator>(mem_.entries()));
    for (const auto& level : levels_) {
        for (size_t i = level.size(); i > 0; --i) {
            children.push_back(make_unique<TableIterator>(level[i - 1]));
        }
    }
    MergingIterator it(std::move(children));

    // One seek per source, then walk forward; stop at the first key past `end`.
    for (it.seek(start); it.valid() && it.key() <= end; it.next()) {
        if (it.type() == RecordType::Put) { // a tombstone means "deleted": never show it
            out.push_back({it.key(), it.value()});
        }
    }
    return it.ok();
}

vector<Record> DB::dump() const { return read_log(wal_path_); } // reads the full log in sequential order.
