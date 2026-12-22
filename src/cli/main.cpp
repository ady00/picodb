#include <iostream>
#include <string>
#include <sstream>
#include <filesystem>
#include <system_error>
#include "wal/record.h"
#include "wal/log_writer.h"
#include "wal/log_reader.h"

using namespace std;

int main() {
    const string wal_path = "db.log";

    // read the log to handle torn-tail
    size_t valid_bytes = 0;
    vector<Record> initial_records = read_log(wal_path, &valid_bytes); // replay this for validity as well.

    // resize files to cut off any partial records left by torn-tail bugs
    error_code ec;
    if (filesystem::exists(wal_path) && filesystem::file_size(wal_path) > valid_bytes) {
        cerr << "WAL: dropping " << (filesystem::file_size(wal_path) - valid_bytes)
             << " byte(s) of torn tail" << endl;
        filesystem::resize_file(wal_path, valid_bytes, ec);
        if (ec) {
            cerr << "Killing process: unable to truncate WAL: " << ec.message() << endl;
            return 1;
        }
    }

    // the LogWriter will now append to the clean part of the torn tail. 
    LogWriter w(wal_path);
    if (!w.ok()) {
        cerr << "Killing process: unable to open WAL" << endl;
        return 1;
    }

    uint64_t next_seq = initial_records.empty() ? 1 : initial_records.back().seq + 1;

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
                cout << "GET: not implemented yet" << endl;
                break;
            }
            if (cmd == "SCAN") {
                cout << "SCAN: not implemented yet" << endl;
                break;
            }
            if (cmd == "DUMP") {
                vector<Record> records = read_log(wal_path);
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

            Record r;

            if (cmd == "UPDATE" || cmd == "PUT") {
                r.operation = RecordType::Put;
            }
            else if (cmd == "DELETE") {
                r.operation = RecordType::Delete;
            }
            else {
                cerr << "invalid operation type." << endl;
                break;
            }

            if (key.empty()) {
                cerr << "key must not be empty!" << endl;
                break;
            }

            r.key = key;
            r.value = val;
            r.seq = next_seq;
            next_seq++;

            bool worked = w.append(r);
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