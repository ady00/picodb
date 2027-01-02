#include "db/table_iterator.h"

using namespace std;

TableIterator::TableIterator(const TableReader& table) : table_(table) {}

void TableIterator::seek(const string& target) {
    // Find the first block whose last key is >= target
    const vector<TableReader::IndexEntry>& index = table_.index();
    size_t left = 0;
    size_t right = index.size();
    while (left < right) {
        size_t mid = left + (right - left) / 2;
        if (index[mid].last_key < target) {
            left = mid + 1;
        } else {
            right = mid;
        }
    }

    // left == index.size() means target is bigger than every key: load leaves rows_ empty (!valid()).
    load(left);

    while (valid() && key() < target) {
        i_++;
    }
}

bool TableIterator::valid() const { return i_ < rows_.size(); }

void TableIterator::next() {
    i_++;
    if (i_ == rows_.size() && block_ + 1 < table_.index().size()) {
        load(block_ + 1);
    }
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
