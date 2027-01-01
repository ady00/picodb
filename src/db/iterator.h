#pragma once

#include <string>
#include "wal/record.h"

// A cursor over sorted entries: the memtable, one table, or a merge of several.
class Iterator {
public:
    virtual ~Iterator() = default; // virtual

    virtual void seek(const std::string& target) = 0; // go to the first entry with key >= target
    virtual bool valid() const = 0;                   // false once past the last entry
    virtual void next() = 0;

    virtual const std::string& key() const = 0;
    virtual RecordType type() const = 0;
    virtual const std::string& value() const = 0;

    virtual bool ok() const { return true; } // false once a corrupt block was hit
};
