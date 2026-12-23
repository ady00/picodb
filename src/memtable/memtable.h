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
};

class MemTable {
private:
    std::map<std::string, Entry> table;

public:
    // handles insertions + overwrites
    void put(const std::string& key, const std::string& value);

    void del(const std::string& key);

    LookupStatus get(const std::string& key, std::string& value_out) const;


};