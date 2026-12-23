#include "db/db.h"
#include <filesystem>
#include <system_error>
#include "wal/log_reader.h"

using namespace std;

bool DB::open(const string& wal_path) {
    wal_path_ = wal_path;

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
    return true;
}

// getters
const string& DB::error() const { return error_; }
size_t DB::dropped_bytes() const { return dropped_bytes_; }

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

    return true; 
}

LookupStatus DB::get(const string& key, string& value_out) const {
    return mem_.get(key, value_out);
}

vector<Record> DB::dump() const { return read_log(wal_path_); } // reads the full log in sequential order.
