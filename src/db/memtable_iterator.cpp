#include "db/memtable_iterator.h"

using namespace std;

MemTableIterator::MemTableIterator(const map<string, Entry>& entries) : map_(entries), it_(entries.end()) {}

void MemTableIterator::seek(const string& target) {
    it_ = map_.lower_bound(target); // first key >= target, or end() if there is none
}

bool MemTableIterator::valid() const { return it_ != map_.end(); }

void MemTableIterator::next() {
    ++it_;
}

const string& MemTableIterator::key() const { return it_->first; }

RecordType MemTableIterator::type() const {
    if (it_->second.isDeleted) {
        return RecordType::Delete;
    }
    return RecordType::Put;
}

const string& MemTableIterator::value() const { return it_->second.val; }
