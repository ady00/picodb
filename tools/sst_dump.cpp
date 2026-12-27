// Prints an .sst file in readable form: usage  sst_dump 000001.sst [more.sst ...]
#include <filesystem>
#include <iostream>
#include <string>
#include "sstable/table_reader.h"

using namespace std;

int main(int argc, char** argv) {
    if (argc < 2) {
        cerr << "usage: sst_dump FILE.sst [FILE.sst ...]" << endl;
        return 2;
    }
    int status = 0;
    for (int i = 1; i < argc; ++i) {
        string path = argv[i];
        TableReader table;
        if (!table.open(path)) {
            cerr << path << ": not a valid table (bad footer, magic or index)" << endl;
            status = 1;
            continue;
        }

        cout << path << ": " << filesystem::file_size(path) << " bytes, "
             << table.index().size() << " block(s)" << endl;
        const string& f = table.filter();
        cout << "filter: " << f.size() - 1 << " bytes (" << (f.size() - 1) * 8 << " bits), k = "
             << static_cast<int>(static_cast<unsigned char>(f.back())) << endl;
        cout << "index:" << endl;
        for (size_t b = 0; b < table.index().size(); ++b) {
            const TableReader::IndexEntry& e = table.index()[b];
            cout << "  block " << b << "  offset " << e.offset << "  size " << e.size
                 << "  last_key " << e.last_key << endl;
        }

        cout << "entries:" << endl;
        size_t count = 0;
        bool ok = table.for_each([&](const string& key, RecordType type, const string& value) {
            if (type == RecordType::Put) {
                cout << "  PUT " << key << ": " << value << endl;
            } else {
                cout << "  DELETE " << key << endl;
            }
            count++;
        });
        if (!ok) {
            cerr << path << ": corrupt block after " << count << " entries" << endl;
            status = 1;
        } else {
            cout << count << " entries" << endl;
        }
    }
    return status;
}
