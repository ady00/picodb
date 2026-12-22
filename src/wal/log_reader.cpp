#include "wal/log_reader.h"
#include <fstream>
#include <iterator>
#include <utility>

std::vector<Record> read_log(const std::string& path, size_t* valid_bytes) {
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
    return records;
}
