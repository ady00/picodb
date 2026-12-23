#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "wal/log_writer.h"
#include "wal/record.h"
#include "memtable/memtable.h"

// The storage engine: owns the WAL, the memtable and the sequence counter.
class DB {
private:
    bool append(RecordType op, const std::string& key, const std::string& value); // add a record to WAL

    std::string wal_path_;
    std::optional<LogWriter> writer_; 
    uint64_t next_seq_ = 1;
    size_t dropped_bytes_ = 0;
    std::string error_;
    MemTable mem_; 

public:
    // open a WAL to get sequence #s and replay; cut off torn paths
    bool open(const std::string& wal_path);

    const std::string& error() const; // error handler for open(wal_path)
    size_t dropped_bytes() const;

    bool put(const std::string& key, const std::string& value); // PUT / UPDATE
    bool del(const std::string& key);                           // DELETE

    // GET: Found fills value_out; Deleted (tombstone) and NotFound (never written) don't.
    // Stage 2: memtable only. Stage 5: memtable, then SSTables newest -> oldest.
    LookupStatus get(const std::string& key, std::string& value_out) const;

    std::vector<Record> dump() const; // dump all WAL records in sequence order
};
