#pragma once

#include <map>
#include <string>
#include "db/iterator.h"
#include "memtable/memtable.h"

// Walks the memtable's map in key order. Deleted keys come out as RecordType::Delete.
class MemTableIterator : public Iterator {
public:
    explicit MemTableIterator(const std::map<std::string, Entry>& entries);

    void seek(const std::string& target) override;
    bool valid() const override;
    void next() override;
    const std::string& key() const override;
    RecordType type() const override;
    const std::string& value() const override;

private:
    const std::map<std::string, Entry>& map_;
    std::map<std::string, Entry>::const_iterator it_;
};
