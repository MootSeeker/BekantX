// Checksum of the stored settings. Implemented in Firmware/common.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bekantx {

// CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final XOR.
uint16_t Crc16(const uint8_t* data, size_t len);

}  // namespace bekantx
