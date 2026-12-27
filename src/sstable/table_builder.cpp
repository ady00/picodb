#include "sstable/table_builder.h"
#include <cassert>
#include <fcntl.h>
#include <unistd.h>
#include "sstable/bloom.h"
#include "util/coding.h"
#include "util/crc32.h"
#include "util/file.h"
#include "util/hash.h"

using namespace std;

void TableBuilder::add(const string& key, RecordType type, const string& value) {
    bool first_key = file_.empty() && block_.empty();
    assert(first_key || key > last_key_); // keys must be sorted
    hashes_.push_back(fnv1a(key)); 

    // entry: type(1) klen(4) key vlen(4) value
    block_.push_back(static_cast<char>(type));
    write_32b(block_, static_cast<uint32_t>(key.size()));
    block_ += key;
    write_32b(block_, static_cast<uint32_t>(value.size()));
    block_ += value;

    last_key_ = key;
    if (block_.size() >= kBlockSize) {
        end_block();
    }
}

void TableBuilder::end_block() {
    if (block_.empty()) {
        return;
    }
    write_32b(block_, crc32(block_)); // add crc for validity

    // index entry: klen(4) last_key offset(8) size(8)
    write_32b(index_, static_cast<uint32_t>(last_key_.size()));
    index_ += last_key_;
    write_64b(index_, file_.size()); // offset to find exact start-byte
    write_64b(index_, block_.size());

    file_ += block_;
    block_.clear();
}

bool TableBuilder::finish(const string& path) {
    end_block();

    uint64_t index_offset = file_.size();
    write_32b(index_, crc32(index_));
    uint64_t index_size = index_.size();
    file_ += index_;

    // filter block: bits | k(1) | crc(4)
    uint64_t filter_offset = file_.size();
    string filter = build_filter(hashes_, kBloomBitsPerKey);
    write_32b(filter, crc32(filter));
    uint64_t filter_size = filter.size();
    file_ += filter;

    // FOOTER. always last 40 bytes
    write_64b(file_, filter_offset);
    write_64b(file_, filter_size);
    write_64b(file_, index_offset);
    write_64b(file_, index_size);
    write_64b(file_, kMagic);

    // O_TRUNC: overwrite any half-written file left by an earlier crash
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return false;
    }
    bool ok = write_all(fd, file_.data(), file_.size()) && sync_to_disk(fd); // same as DB write
    ::close(fd);
    if (!ok) {
        return false;
    }
    return sync_dir(path); // the new file's name lives in the directory
}
