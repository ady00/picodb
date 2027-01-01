#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include "db/iterator.h"
#include "sstable/table_reader.h"

// Walks one .sst file in key order, holding only one block's rows in memory at a time.
class TableIterator : public Iterator {
public:
    explicit TableIterator(const TableReader& table);

    void seek(const std::string& target) override;
    bool valid() const override;
    void next() override;
    const std::string& key() const override;
    RecordType type() const override;
    const std::string& value() const override;
    bool ok() const override;

private:
    void load(size_t block); // rows_ = that block's rows, i_ = 0; past the last block -> empty

    const TableReader& table_;
    size_t block_ = 0;                     // which block rows_ came from
    std::vector<TableReader::Row> rows_;
    size_t i_ = 0;                         // current row inside rows_
    bool corrupt_ = false;
};
