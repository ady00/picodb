#include "wal/log_writer.h"
#include <fstream>
#include <iostream>

using namespace std;

LogWriter::LogWriter(string path) {
    output_file = ofstream(path, std::ios::binary | std::ios::app); // open in append-mode
    if (!output_file.is_open()) {
        cerr << "Fatal: Unable to open WAL." << endl;
        return;
    }
}

bool LogWriter::append(const Record& r) {
    string record = encode_record(r);
    if (!output_file.write(record.data(), record.size())) return false; // something went wrong
    if (!output_file.flush()) return false; // couldn't flush

    return true;
}

bool LogWriter::ok() const {
    if (!output_file.is_open()) {
        return false;
    }
    return true; 
}

LogWriter::~LogWriter() {
    output_file.close(); // not necessary but good practice.
}
