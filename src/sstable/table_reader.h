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

    const std::string& path() const { return path_; }
    const std::vector<IndexEntry>& index() const { return index_; }

private:
    std::string path_;
    std::vector<IndexEntry> index_; // sorted by last_key
};
