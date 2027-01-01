#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "memtable/memtable.h"   // LookupStatus
#include "wal/record.h"         // RecordType

// Reads one .sst file written by TableBuilder.
class TableReader {
public:
    struct IndexEntry {
        std::string last_key; 
        uint64_t offset;      
        uint64_t size; // block length, including its crc
    };

    bool open(const std::string& path); // read the footer + index for successive scans.

    LookupStatus get(const std::string& key, std::string& value_out) const; // finds/reads/and scans the block with the requisite key and value output. 
    // LookupStatus indicates if the key exists, is deleted, or DNE

    // Calls fn for every entry, in key order. False if a block is corrupt (used by sst_dump).
    bool for_each(const std::function<void(const std::string& key, RecordType type,
                                           const std::string& value)>& fn) const;

    struct Row {
        std::string key;
        RecordType type;
        std::string value;
    };
    // Appends every entry to out, in key order. False if a block is corrupt (used by compaction).
    bool read_all(std::vector<Row>& out) const;
    // Appends the entries of block i (an index into index()). False if the block is corrupt.
    bool read_block(size_t i, std::vector<Row>& out) const;

    const std::string& path() const { return path_; }
    const std::vector<IndexEntry>& index() const { return index_; }
    const std::string& filter() const { return filter_; }      // bloom bits | k (crc removed)
    uint64_t blocks_read() const { return blocks_read_; }       // data blocks get() read from disk

private:
    std::string path_;
    std::vector<IndexEntry> index_; // sorted by last_key
    std::string filter_;
    mutable uint64_t blocks_read_ = 0; // mutable: get() is const but still counts
};
