// EEPROM layout: two copies of one 64-byte record. The valid copy with the newer generation wins, a
// write always goes to the other copy, so one copy stays valid at every instant.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bekantx::storage {

inline constexpr size_t kPageSize = 8;
inline constexpr size_t kRecordSize = 64;
inline constexpr uint8_t kRecordAddress[2] = {0, 64};
inline constexpr uint8_t kMemorySlotCount = 4;

inline constexpr uint16_t kMagic = 0xBE4A;
inline constexpr uint8_t kLayoutVersion = 1;

// Offsets inside a record, little-endian.
inline constexpr size_t kOffMagic = 0;        // u16
inline constexpr size_t kOffVersion = 2;      // u8
inline constexpr size_t kOffValidBitmap = 3;  // u8, bit n = slot n is used
inline constexpr size_t kOffGeneration = 4;   // u16, newer = (int16_t)(a - b) > 0
inline constexpr size_t kOffSlots = 8;        // 4 x s32, 0.1 mm above the lower limit
inline constexpr size_t kOffReserved = 24;    // zero
inline constexpr size_t kOffCrc = 62;         // u16, link::Crc16 over bytes 0..61, written last

}  // namespace bekantx::storage
