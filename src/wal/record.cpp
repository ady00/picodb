#include "wal/record.h"
#include "util/crc32.h"
#include "util/coding.h"

using namespace std;

// record: type│seq│klen│key│vlen│value│
// then, compute checksum via crc
// finalized record: crc │ payload_len │ payload

string encode_record(const Record& r) {
    string payload = "";
    char type = static_cast<char>(r.operation);
    payload.push_back(type);
    write_64b(payload, r.seq);
    write_32b(payload, static_cast<uint32_t>(r.key.size()));
    payload += r.key;
    write_32b(payload, static_cast<uint32_t>(r.value.size()));
    payload += r.value;

    uint32_t crc = crc32(payload);

    string final_record = "";
    write_32b(final_record, crc);
    write_32b(final_record, static_cast<uint32_t>(payload.size()));
    final_record += payload;

    return final_record;

}

bool decode_record(const char* p, size_t available, Record& out, size_t& used) {
    if (available < 8) return false; // not a full header
    uint32_t crc = read_32b(p);
    uint32_t payload_len = read_32b(p + 4);

    if (payload_len > available - 8) return false; // torn tail

    const char* payload = p + 8;
    if (crc32(payload, payload_len) != crc) return false; 

    const char* q = payload;
    size_t left = payload_len;

    if (left < 1 + 8 + 4) return false; // type + seq + klen
    uint8_t type = static_cast<uint8_t>(q[0]);
    if (type != 1 && type != 2) return false; // only Put (1) / Delete (2) are valid
    uint64_t seq = read_64b(q + 1);
    uint32_t klen = read_32b(q + 9);
    q += 13;
    left -= 13;

    if (klen > left) return false;
    string key(q, klen); // construct a string w character pointer and length
    q += klen;
    left -= klen;

    if (left < 4) return false;
    uint32_t vlen = read_32b(q);
    q += 4;
    left -= 4;

    if (vlen != left) return false; // the value must fill the rest of the payload exactly
    string value(q, vlen);

    out = Record{static_cast<RecordType>(type), seq, std::move(key), std::move(value)};
    used = 8 + static_cast<size_t>(payload_len);
    return true;
}
