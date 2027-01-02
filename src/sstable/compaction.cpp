#include "sstable/compaction.h"
#include <memory>
#include <utility>
#include "db/merging_iterator.h"
#include "db/table_iterator.h"

using namespace std;

// MERGE TABLES !
bool merge_tables(const vector<const TableReader*>& inputs, bool drop_tombstones,
                  TableBuilder& out, size_t& added) {
    vector<unique_ptr<Iterator>> children;
    for (const TableReader* table : inputs) {
        children.push_back(make_unique<TableIterator>(*table)); // inputs are newest first, so children are too
    }
    MergingIterator it(std::move(children));

    added = 0;
    for (it.seek(""); it.valid(); it.next()) {
        if (it.type() == RecordType::Delete && drop_tombstones) {
            continue;
        }
        out.add(it.key(), it.type(), it.value());
        added++;
    }
    return it.ok(); // false if any input hit a corrupt block (the caller then never writes `out`)
}
