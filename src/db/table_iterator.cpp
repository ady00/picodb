#include "db/table_iterator.h"

using namespace std;

TableIterator::TableIterator(const TableReader& table) : table_(table) {}

void TableIterator::seek(const string& target) {
    // TODO
    // 1. binary search index() for the first block whose last_key >= target (same search as get())
    // 2. load(that block)            (index().size() if none: load leaves rows_ empty, so !valid())
    // 3. while valid() and key() < target: next()   (never leaves the block: its last_key >= target)
    (void)target;
    load(table_.index().size());
}

bool TableIterator::valid() const { return i_ < rows_.size(); }

void TableIterator::next() {
    // TODO
    // 1. i_++
    // 2. if i_ reached rows_.size() and there is a block after block_: load(block_ + 1)
}

const string& TableIterator::key() const { return rows_[i_].key; }
RecordType TableIterator::type() const { return rows_[i_].type; }
const string& TableIterator::value() const { return rows_[i_].value; }
bool TableIterator::ok() const { return !corrupt_; }

void TableIterator::load(size_t block) {
    block_ = block;
    rows_.clear();
    i_ = 0;
    if (block < table_.index().size() && !table_.read_block(block, rows_)) {
        corrupt_ = true;
        rows_.clear(); // never hand out rows from a bad block
    }
}
