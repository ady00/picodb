#pragma once

#include <string>
#include <map>

struct Entry {
    std::string val;
    bool isDeleted = false;
};

enum class LookupStatus {
    Found = 1,
    Deleted = 2,
    NotFound = 3,
    Corrupt = 4,   // an SSTable block failed its checks
};

class MemTable {
private:
    std::map<std::string, Entry> table;
    size_t bytes = 0; // approximate bytes written since this memtable was created

public:
    // handles insertions + overwrites
    void put(const std::string& key, const std::string& value);

    void del(const std::string& key);

    LookupStatus get(const std::string& key, std::string& value_out) const;

    size_t approximate_bytes() const { return bytes; } // DB flushes when this gets too big
    const std::map<std::string, Entry>& entries() const { return table; } // sorted; for the flush


};