#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include "wal/record.h"
#include "db/db.h"

using namespace std;

int main() {
    const string wal_path = "db.log";

    // startup (torn-tail truncation, opening the WAL, resuming seq) now in DB::open
    DB db;
    bool opened = db.open(wal_path); // change to (wal_path, 20) to test bytes
    if (db.dropped_bytes() > 0) {
        cerr << "WAL: dropping " << db.dropped_bytes() << " byte(s) of torn tail ending" << endl;
    }
    if (!opened) {
        cerr << "Killing process: " << db.error() << endl;
        return 1;
    }

    while (true) { 
        string input;
        cout << "Current instruction: ";
        while (getline(cin, input)) {
            if (input.empty()) break;
            istringstream iss(input);
            string cmd, key, val;

            if (iss >> cmd >> key) {
                getline(iss >> ws, val);
            }

            if (cmd == "EXIT") {
                return 0; // leaves both loops. destructor closes the file
            }
            if (cmd == "GET") {
                if (key.empty()) {
                    cerr << "key must not be empty!" << endl;
                    break;
                }
                string value;
                if (db.get(key, value) == LookupStatus::Found) {
                    cout << value << endl;
                } else {
                    cout << "(not found)" << endl; // Deleted and NotFound look the same
                }
                break;
            }
            if (cmd == "SCAN") {
                string end;
                istringstream(val) >> end; // SCAN start end: `key` is start, the next word is end
                if (key.empty() || end.empty()) {
                    cerr << "usage: SCAN start end" << endl;
                    break;
                }
                vector<pair<string, string>> rows;
                if (!db.scan(key, end, rows)) {
                    cerr << "SCAN failed: a table block is corrupt" << endl;
                    break;
                }
                for (const auto& [k, v] : rows) {
                    cout << k << ": " << v << endl;
                }
                cout << rows.size() << " key(s)" << endl;
                break;
            }
            if (cmd == "DUMP") {
                vector<Record> records = db.dump();
                if (records.empty()) cout << "(log is empty)" << endl;
                for (const Record& rec : records) {
                    if (rec.operation == RecordType::Put) {
                        cout << "#" << rec.seq << " PUT " << rec.key << ": " << rec.value << endl;
                    } else {
                        cout << "#" << rec.seq << " DELETE " << rec.key << endl;
                    }
                }
                break;
            }

            RecordType op;

            if (cmd == "UPDATE" || cmd == "PUT") {
                op = RecordType::Put;
            }
            else if (cmd == "DELETE") {
                op = RecordType::Delete;
            }
            else {
                cerr << "invalid operation type." << endl;
                break;
            }

            if (key.empty()) {
                cerr << "key must not be empty!" << endl;
                break;
            }

            // DB builds the record, assigns the seq number and appends it to the WAL
            bool worked = (op == RecordType::Put) ? db.put(key, val) : db.del(key);
            if (!worked) {
                cerr << "Killing process: unable to write command to WAL" << endl;
                return 1;
            } else {
                cout << "OK" << endl;
            }

            break;

        }
        if (!cin) { // getline failed: input ended (Ctrl-D, or the end of piped input)
            cout << endl;
            return 0;
        }
    }
}

/*
coding.h  →  record.h  →  crc32.h  →  LogWriter  →  command loop  →  LogReader + DUMP  →  resume seq
 (bytes)     (shape)     (checksum)   (file out)     (main.cpp)       (file in)            (startup)
*/