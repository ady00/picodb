#include "db/memtable_iterator.h"

using namespace std;

MemTableIterator::MemTableIterator(const map<string, Entry>& entries) : map_(entries), it_(entries.end()) {}

void MemTableIterator::seek(const string& target) {
    // TODO: it_ = the first entry with key >= target (std::map has a member function for exactly this)
    (void)target;
    it_ = map_.end();
}

bool MemTableIterator::valid() const { return it_ != map_.end(); }

void MemTableIterator::next() {
    // TODO: move it_ forward one entry
}

const string& MemTableIterator::key() const { return it_->first; }

RecordType MemTableIterator::type() const {
    if (it_->second.isDeleted) {
        return RecordType::Delete;
    }
    return RecordType::Put;
}

const string& MemTableIterator::value() const { return it_->second.val; }
