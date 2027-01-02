#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "wal/log_writer.h"
#include "wal/record.h"
#include "memtable/memtable.h"
#include "sstable/table_reader.h"

// The storage engine: owns the WAL, the memtable and the sequence counter.
class DB {
private:
    bool append(RecordType op, const std::string& key, const std::string& value); // add a record to WAL
    bool flush();                                                                 // memtable -> new .sst, then empty WAL + memtable
    bool write_manifest();
    bool compact_levels();      // after a flush: compact every level that has kCompactTrigger tables
    bool compact(size_t level); // merge all of `level` into one new table at level + 1
    std::string file_path(const std::string& name) const; // name inside the WAL's directory

    std::string wal_path_;
    std::optional<LogWriter> writer_; 
    uint64_t next_seq_ = 1;
    size_t dropped_bytes_ = 0;
    std::string error_;
    MemTable mem_; 
    static constexpr size_t kFlushBytes = 4 * 1024 * 1024; // flush the memtable at 4mb roughly
    size_t flush_bytes_ = kFlushBytes;
    std::vector<std::vector<TableReader>> levels_;
    uint64_t next_file_ = 1; // next sst #
    static constexpr size_t kCompactTrigger = 4; // compact a level once it holds this many tables
    int lock_fd_ = -1; // holds the LOCK file's flock for the DB's lifetime

public:
    ~DB(); // closes the LOCK fd, which releases the lock

    // open a WAL to get sequence #s and replay; cut off torn paths
    // flush_bytes: memtable size that triggers a flush (tests pass something tiny)
    bool open(const std::string& wal_path, size_t flush_bytes = kFlushBytes);

    const std::string& error() const; // error handler for open(wal_path)
    size_t dropped_bytes() const;

    bool put(const std::string& key, const std::string& value); // PUT / UPDATE
    bool del(const std::string& key);                           // DELETE

    LookupStatus get(const std::string& key, std::string& value_out) const; // GET VALUE

    // SCAN: every live key in [start, end] (both ends included), in key order, newest value of each.
    // False if a table block is corrupt.
    bool scan(const std::string& start, const std::string& end,
              std::vector<std::pair<std::string, std::string>>& out) const;

    std::vector<Record> dump() const; // dump all WAL records in sequence order
    size_t table_count() const;             // all levels
    size_t table_count(size_t level) const; // one level (0 if it doesn't exist)
    size_t level_count() const;
};
