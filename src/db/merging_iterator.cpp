#include "db/merging_iterator.h"
#include <utility>

using namespace std;

MergingIterator::MergingIterator(vector<unique_ptr<Iterator>> children) : children_(std::move(children)) {}

void MergingIterator::seek(const string& target) {
    // TODO
    // 1. seek every child to target
    // 2. find_smallest()
    (void)target;
    cur_ = nullptr;
}

bool MergingIterator::valid() const { return cur_ != nullptr; }

void MergingIterator::next() {
    // TODO
    // 1. string current = key();   COPY it: key() refers into a child that is about to move
    // 2. every valid child whose key() == current: next()   (older versions are skipped here)
    // 3. find_smallest()
}

const string& MergingIterator::key() const { return cur_->key(); }
RecordType MergingIterator::type() const { return cur_->type(); }
const string& MergingIterator::value() const { return cur_->value(); }

bool MergingIterator::ok() const {
    for (const auto& child : children_) {
        if (!child->ok()) {
            return false;
        }
    }
    return true;
}

void MergingIterator::find_smallest() {
    // TODO: linear scan like merge_tables. Strict < keeps the first (newest) child on a tie.
    cur_ = nullptr;
}
