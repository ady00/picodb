#include "sstable/table_reader.h"
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>
#include "sstable/bloom.h"
#include "sstable/table_builder.h" // kMagic, kFooterSize, RecordType
#include "util/coding.h"
#include "util/crc32.h"

using namespace std;

// Reads n bytes starting at offset.
static bool read_at(const string& path, uint64_t offset, uint64_t n, string& out) {
    ifstream in(path, ios::binary);
    out.resize(n);
    in.seekg(static_cast<streamoff>(offset));
    in.read(out.data(), static_cast<streamsize>(n));
    return static_cast<uint64_t>(in.gcount()) == n;
}

// CRC checker for validity
static bool crc_ok(const string& data) {
    if (data.size() < 4) {
        return false;
    }
    size_t body = data.size() - 4;
    return crc32(data.data(), body) == read_32b(data.data() + body);
}

// Parses one entry at p: type(1) klen(4) key vlen(4) value. Moves p forward.
// False if it runs past `remaining` bytes or has an unknown type.
static bool next_entry(const char*& p, size_t& remaining, uint8_t& type, string& key, string& value) {
    if (remaining < 5) return false;
    type = static_cast<uint8_t>(p[0]);
    uint32_t klen = read_32b(p + 1);
    p += 5;
    remaining -= 5;

    if (klen > remaining) return false;
    key.assign(p, klen);
    p += klen;
    remaining -= klen;

    if (remaining < 4) return false;
    uint32_t vlen = read_32b(p);
    p += 4;
    remaining -= 4;

    if (vlen > remaining) return false;
    value.assign(p, vlen);
    p += vlen;
    remaining -= vlen;

    return type == static_cast<uint8_t>(RecordType::Put) || type == static_cast<uint8_t>(RecordType::Delete);
}

bool TableReader::open(const string& path) {
    error_code ec;
    uint64_t size = filesystem::file_size(path, ec);
    if (ec || size < TableBuilder::kFooterSize) {
        return false;
    }

    // footer: filter_offset(8) filter_size(8) index_offset(8) index_size(8) magic(8)
    uint64_t footer_start = size - TableBuilder::kFooterSize;
    string footer;
    if (!read_at(path, footer_start, TableBuilder::kFooterSize, footer)) {
        return false;
    }
    uint64_t filter_offset = read_64b(footer.data());
    uint64_t filter_size = read_64b(footer.data() + 8);
    uint64_t index_offset = read_64b(footer.data() + 16);
    uint64_t index_size = read_64b(footer.data() + 24);
    uint64_t magic = read_64b(footer.data() + 32);
    if (magic != TableBuilder::kMagic) {
        return false;
    }

    // index, then filter, then footer, with no gaps (each subtraction is checked first, so no overflow)
    // filter is at least k(1) + crc(4)
    if (filter_offset > footer_start || filter_size != footer_start - filter_offset || filter_size < 5) {
        return false;
    }
    if (index_offset > filter_offset || index_size != filter_offset - index_offset || index_size < 4) {
        return false;
    }

    string filter;
    if (!read_at(path, filter_offset, filter_size, filter) || !crc_ok(filter)) {
        return false;
    }
    filter.resize(filter.size() - 4); // drop the crc: bits | k

    string index;
    if (!read_at(path, index_offset, index_size, index) || !crc_ok(index)) {
        return false;
    }

    // index entries: klen(4) last_key offset(8) size(8), then the crc(4)
    vector<IndexEntry> entries;
    const char* p = index.data();
    size_t left = index.size() - 4;
    while (left > 0) {
        if (left < 4) return false;
        uint32_t klen = read_32b(p);
        p += 4;
        left -= 4;

        if (klen > left) return false;
        IndexEntry e;
        e.last_key.assign(p, klen);
        p += klen;
        left -= klen;

        if (left < 16) return false;
        e.offset = read_64b(p);
        e.size = read_64b(p + 8);
        p += 16;
        left -= 16;

        // a block holds at LEAST its crc, and must end before the index begins
        if (e.size < 4 || e.offset > index_offset || e.size > index_offset - e.offset) {
            return false;
        }
        entries.push_back(std::move(e));
    }

    index_ = std::move(entries); // constant instead of recopying
    filter_ = std::move(filter);
    path_ = path;
    return true;
}

LookupStatus TableReader::get(const string& key, string& value_out) const {
    if (!may_contain(filter_, key)) {
        return LookupStatus::NotFound; // bloom filter: DEF not here, skip
    }

    // binary search: the first block whose last_key >= key is the only one that can hold it
    size_t left = 0;
    size_t right = index_.size(); // right == size() means "no such block"
    while (left < right) {
        size_t mid = left + (right - left) / 2;
        if (index_[mid].last_key < key) {
            left = mid + 1; // mid's keys are all too small: answer is to the right
        } else {
            right = mid; // keep mid in rnage.
        }
    }
    if (left == index_.size()) {
        return LookupStatus::NotFound; // key is past the end of this table
    }
    const IndexEntry& e = index_[left];

    string block;
    blocks_read_++;
    if (!read_at(path_, e.offset, e.size, block) || !crc_ok(block)) {
        return LookupStatus::Corrupt;
    }

    const char* p = block.data();
    size_t remaining = block.size() - 4; // stop before the crc
    uint8_t type;
    string k, v;
    while (remaining > 0) {
        if (!next_entry(p, remaining, type, k, v)) {
            return LookupStatus::Corrupt;
        }
        if (k == key) {
            if (type == static_cast<uint8_t>(RecordType::Delete)) {
                return LookupStatus::Deleted;
            }
            value_out = v;
            return LookupStatus::Found;
        }
        if (k > key) {
            return LookupStatus::NotFound; // sorted: we've passed where it would be
        }
    }
    return LookupStatus::NotFound;
}

bool TableReader::for_each(const function<void(const string&, RecordType, const string&)>& fn) const {
    for (const IndexEntry& e : index_) {
        string block;
        if (!read_at(path_, e.offset, e.size, block) || !crc_ok(block)) {
            return false;
        }
        const char* p = block.data();
        size_t remaining = block.size() - 4;
        uint8_t type;
        string k, v;
        while (remaining > 0) {
            if (!next_entry(p, remaining, type, k, v)) {
                return false;
            }
            fn(k, static_cast<RecordType>(type), v);
        }
    }
    return true;
}

bool TableReader::read_all(vector<Row>& out) const {
    for (size_t i = 0; i < index_.size(); i++) {
        if (!read_block(i, out)) {
            return false;
        }
    }
    return true;
}

bool TableReader::read_block(size_t i, vector<Row>& out) const {
    const IndexEntry& e = index_[i];
    string block;
    if (!read_at(path_, e.offset, e.size, block) || !crc_ok(block)) {
        return false;
    }
    const char* p = block.data();
    size_t remaining = block.size() - 4;
    Row row;
    uint8_t type;
    while (remaining > 0) {
        if (!next_entry(p, remaining, type, row.key, row.value)) {
            return false;
        }
        row.type = static_cast<RecordType>(type);
        out.push_back(row);
    }
    return true;
}
