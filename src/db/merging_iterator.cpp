#include "db/merging_iterator.h"
#include <utility>

using namespace std;

MergingIterator::MergingIterator(vector<unique_ptr<Iterator>> children) : children_(std::move(children)) {}

void MergingIterator::seek(const string& target) {
    for (auto& child : children_) {
        child->seek(target);
    }
    find_smallest();
}

bool MergingIterator::valid() const { return cur_ != nullptr; }

void MergingIterator::next() {
    string current = key();

    for (auto& child : children_) {
        if (child->valid() && child->key() == current) {
            child->next();
        }
    }
    find_smallest();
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
    // Linear scan over the children (like merge_tables)
    cur_ = nullptr;
    for (auto& child : children_) {
        if (!child->valid()) {
            continue;
        }
        if (cur_ == nullptr || child->key() < cur_->key()) {
            cur_ = child.get();
        }
    }
}
