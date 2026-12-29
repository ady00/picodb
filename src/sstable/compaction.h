#pragma once

#include <cstddef>
#include <vector>
#include "sstable/table_builder.h"
#include "sstable/table_reader.h"

// K-way merge of sorted tables into one sorted stream for `out`.
// Returns false if any input has a corrupt block.


bool merge_tables(const std::vector<const TableReader*>& inputs, bool drop_tombstones,
                  TableBuilder& out, size_t& added);
