#include "wal/log_reader.h"
#include <fstream>
#include <iterator>
#include <utility>

// STOP-REASON: is there an intact record starting at ANY offset in data[from, end)?
bool intact_record_after(const std::string& data, size_t from) {
    Record scratch;
    size_t used = 0;
    for (size_t i = from; i < data.size(); ++i) {
        if (decode_record(data.data() + i, data.size() - i, scratch, used)) return true;
    }
    return false;
}

std::vector<Record> read_log(const std::string& path, size_t* valid_bytes, LogEnd* end) {
    std::ifstream in(path, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    std::vector<Record> records; // file is held in memory; fine with WAL flushes to memtable
    size_t pos = 0;
    Record r;
    size_t used = 0;
    while (decode_record(data.data() + pos, data.size() - pos, r, used)) { // decode_record returns a bool
        records.push_back(std::move(r));
        pos += used;
    }
    // the loop ends at the end of the data OR at the first bad record

    // pos marks the end of the last intact record (for torn-tail management)
    if (valid_bytes) *valid_bytes = pos;

    // STOP-REASON: classify why the loop stopped (only computed if the caller asked)
    if (end) {
        if (pos == data.size()) {
            *end = LogEnd::Clean;                       // consumed everything
        } else if (intact_record_after(data, pos + 1)) {
            *end = LogEnd::Corrupt;                     // good data exists beyond the bad record
        } else {
            *end = LogEnd::TornTail;                    // only junk from here.
        }
    }
    return records;
}
