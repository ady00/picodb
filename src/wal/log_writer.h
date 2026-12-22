#pragma once

#include <string>
#include "wal/record.h"
#include <fstream>

class LogWriter {
    private:
        std::ofstream output_file;
    public:
        LogWriter(std::string path); //opens the file in binary + append mode

        bool append(const Record& r); // encode and write a record

        bool ok() const; // is the file open?

        ~LogWriter(); // destructor - close the file safely
};