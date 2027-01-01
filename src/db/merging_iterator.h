#pragma once

#include <memory>
#include <string>
#include <vector>
#include "db/iterator.h"

// Merges sorted children into one sorted stream with one entry per key: the newest version.
// Children are NEWEST FIRST (memtable, then level 0 newest -> oldest, then level 1, ...).
// Tombstones are passed through; the caller decides whether to hide or keep them.
class MergingIterator : public Iterator {
public:
    explicit MergingIterator(std::vector<std::unique_ptr<Iterator>> children);

    void seek(const std::string& target) override;
    bool valid() const override;
    void next() override;
    const std::string& key() const override;
    RecordType type() const override;
    const std::string& value() const override;
    bool ok() const override; // true only if every child is ok

private:
    void find_smallest(); // cur_ = the child with the smallest key (first child wins ties), or nullptr

    std::vector<std::unique_ptr<Iterator>> children_;
    Iterator* cur_ = nullptr; // points into children_; never owns
};
