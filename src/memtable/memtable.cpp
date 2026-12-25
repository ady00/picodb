#include "memtable.h"

void MemTable::put(const std::string& key, const std::string& value) {
    table[key] = Entry{value, false};
    bytes += key.size() + value.size(); // ponytail: overwrites add too, so this overestimates; fine for a flush trigger
}

void MemTable::del(const std::string& key) {
    table[key] = Entry{"", true}; // mark as deleted no matter what
    bytes += key.size();
}

LookupStatus MemTable::get(const std::string& key, std::string& value_out) const {
    if (!table.contains(key)) {
        return LookupStatus::NotFound;
    }
    auto it = table.find(key);
    Entry e = it->second;
    if (e.isDeleted) return LookupStatus::Deleted;
    value_out = e.val;

    return LookupStatus::Found;
}