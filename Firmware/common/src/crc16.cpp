#include "bekantx/crc16.hpp"

namespace bekantx {

uint16_t Crc16(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000u) != 0 ? (crc << 1) ^ 0x1021u : crc << 1;
        }
        crc &= 0xFFFFu;
    }
    return static_cast<uint16_t>(crc);
}

}  // namespace bekantx
