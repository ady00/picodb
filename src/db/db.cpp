#include "db/db.h"
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/file.h>
#include <system_error>
#include <unistd.h>
#include "sstable/compaction.h"
#include "sstable/table_builder.h"
#include "util/file.h"
#include "wal/log_reader.h"

using namespace std;

// MANIFEST format (text):   next_file 3 / last_seq 120 / table 000001.sst / table 000002.sst
// A missing MANIFEST means a fresh database.

static bool read_manifest(const string& path, uint64_t& next_file, uint64_t& last_seq, vector<string>& tables) {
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
            string name;
            in >> name;
            tables.push_back(name);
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
    vector<string> table_names;
    if (!read_manifest(file_path("MANIFEST"), next_file_, last_seq, table_names)) {
        error_ = "MANIFEST is unreadable";
        return false;
    }
    for (const string& name : table_names) {
        TableReader t;
        if (!t.open(file_path(name))) {
            error_ = "table " + name + " is missing or corrupt";
            return false;
        }
        tables_.push_back(t);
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
size_t DB::table_count() const { return tables_.size(); }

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
    tables_.push_back(table);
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

    if (tables_.size() >= kCompactTrigger) {
        return compact();
    }
    return true;
}

static string table_name(uint64_t n) {
    string name = to_string(n);
    if (name.size() < 6) {
        name = string(6 - name.size(), '0') + name;
    }
    return name + ".sst";
}

// Full compaction
bool DB::compact() {
    vector<const TableReader*> inputs;
    for (size_t i = tables_.size(); i > 0; --i) {
        inputs.push_back(&tables_[i - 1]); // newest first
    }

    // drop tombstones: every table is an input, so no older copy can exist anywhere
    TableBuilder builder;
    size_t added = 0;
    if (!merge_tables(inputs, true, builder, added)) {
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
    for (const TableReader& t : tables_) {
        old_paths.push_back(t.path());
    }
    tables_ = std::move(merged); // inputs now points at destroyed TableReaders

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
    for (const TableReader& t : tables_) {
        text += "table " + filesystem::path(t.path()).filename().string() + "\n";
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
// memtable first THEN tables from newest to oldest.
LookupStatus DB::get(const string& key, string& value_out) const {
    LookupStatus status = mem_.get(key, value_out);
    if (status != LookupStatus::NotFound) {
        return status;
    }
    for (size_t i = tables_.size(); i > 0; --i) { // reverse order 
        status = tables_[i - 1].get(key, value_out);
        if (status != LookupStatus::NotFound) {
            return status;
        }
    }
    return LookupStatus::NotFound;
}

vector<Record> DB::dump() const { return read_log(wal_path_); } // reads the full log in sequential order.
