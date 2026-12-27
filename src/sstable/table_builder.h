#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "wal/record.h"   // RecordType (Put / Delete)

// Writes an .sst file from keys/
// layout: data blocks | index block | filter block | footer

// last key of a data block is used in the index block (and byte offset) to mark each one for binary search.
// linear scans in each data block (due to variable key/val length) to find the correct k/v pair.
// 4kb data blocks for efficient OS paging. 

// shoutout: https://medium.com/@vinciabhinav7/cassandra-internals-sstables-the-secret-sauce-that-makes-cassandra-super-fast-3d5badac8eaf
// also shoutout: https://www.bitsxpages.com/p/sorted-string-tables-sst-from-first

class TableBuilder {
public:
    // Keys must arrive in strictly increasing order 
    void add(const std::string& key, RecordType type, const std::string& value);

    // Ends the last block, appends index + footer, writes it to path var, fsyncs
    // True = it worked! 
    bool finish(const std::string& path);

    static constexpr uint64_t kMagic = 0x7069636f64627332; // version 2: spells "picodbs2"
    static constexpr uint64_t kFooterSize = 40; // filter_offset(8) filter_size(8) index_offset(8) index_size(8) magic(8)

private:
    void end_block(); // append block_'s crc, record it in index_, move it into file_

    std::string file_;        // finished data blocks
    std::string block_;       // entries of the block being filled
    std::string index_;       // encoded index entries
    std::string last_key_;    // last key added (becomes the block's index key)
    std::vector<uint32_t> hashes_; // fnv1a of every key (puts AND deletes) for the bloom filter
    static constexpr size_t kBlockSize = 4096;
};
