#pragma once
#include <cstdint>
#include <string>

enum class RecordType : std::uint8_t {
    Put = 1,
    Delete = 2
};
// 1 == PUT; 2 == DELETE
// this avoids writing 0-byte. 0 is never valid.

struct Record {
    RecordType operation;
    uint64_t seq; // sequence number in global counter (timestamp)
    std::string key; 
    std::string value; // empty for deletes
};

std::string encode_record(const Record& r);

bool decode_record(const char* p, size_t available, Record& out, size_t& used);