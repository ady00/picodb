#include "util/crc32.h"

// CRC-32 (IEEE 802.3 / zlib / PNG), bitwise, reflected form.
// 8 shift steps per byte (~300-500 MB/s); a 256-entry lookup table is the upgrade if CRC ever shows up in a profile.
uint32_t crc32(const char* data, size_t n) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        crc ^= static_cast<uint8_t>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 1u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc = crc >> 1;
            }
        }
    }
    return crc ^ 0xFFFFFFFFu;
}
