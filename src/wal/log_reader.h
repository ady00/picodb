#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include "wal/record.h"

// Reads every valid record from the WAL, in write order
std::vector<Record> read_log(const std::string& path, size_t* valid_bytes = nullptr);
