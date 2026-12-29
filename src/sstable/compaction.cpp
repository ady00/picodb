#include "sstable/compaction.h"
#include <string>

using namespace std;

bool merge_tables(const vector<const TableReader*>& inputs, bool drop_tombstones,
                  TableBuilder& out, size_t& added) {
    added = 0;

    vector<vector<TableReader::Row>> tables(inputs.size());
    for (size_t t = 0; t < inputs.size(); t++) {
        if (!inputs[t]->read_all(tables[t])) {
            return false;
        }
    }

    vector<size_t> pos(tables.size(), 0);
    const size_t none = tables.size();
    while (true) {
        // Strict < keeps the earliest input on a tie
        size_t winner = none;
        for (size_t t = 0; t < tables.size(); t++) {
            if (pos[t] == tables[t].size()) {
                continue;
            }
            if (winner == none || tables[t][pos[t]].key < tables[winner][pos[winner]].key) {
                winner = t;
            }
        }
        if (winner == none) {
            break; // done
        }
        const TableReader::Row& e = tables[winner][pos[winner]];

        // Step past this key in every input; the older copies are dropped right here.
        for (size_t t = 0; t < tables.size(); t++) {
            if (pos[t] < tables[t].size() && tables[t][pos[t]].key == e.key) {
                pos[t]++;
            }
        }

        if (e.type == RecordType::Delete && drop_tombstones) {
            continue;
        }
        out.add(e.key, e.type, e.value);
        added++;
    }
    return true;
}
