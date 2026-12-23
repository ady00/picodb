#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include "wal/record.h"

// Why read_log stopped reading.
enum class LogEnd {
    Clean,    // every byte of the file was an intact record
    TornTail, // the file ends in bytes that aren't an intact record, and nothing intact follows them
    Corrupt,  // a bad record with intact records AFTER it
};

// Reads every valid record from the WAL, in write order
// valid_bytes (optional): where the intact records end. end (optional): why reading stopped.
std::vector<Record> read_log(const std::string& path, size_t* valid_bytes = nullptr,
                             LogEnd* end = nullptr);
