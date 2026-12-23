#pragma once

#include <string>
#include "wal/record.h"

class LogWriter {
    private:
        int fd = -1; // POSIX; -1 is NOT OPEN. 0 is OPEN.
    public:
        LogWriter(std::string path); //opens the file in append mode (creates it if missing)

        // A copy would share the fd, and both destructors would close it.
        LogWriter(const LogWriter&) = delete; // prevents automatic copy constructor and copy assignment (don't do this)
        LogWriter& operator=(const LogWriter&) = delete;

        bool append(const Record& r); // encode, write, fsync; true only once it's on disk

        bool ok() const; // is the file open?

        ~LogWriter(); // destructor - close the file.
};
