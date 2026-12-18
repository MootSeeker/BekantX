// Frame and payload encoding, shared by both firmwares. Implemented in Firmware/common (package B1).
#pragma once

#include "bekantx/link_protocol.hpp"

namespace bekantx::link {

enum class DecodeResult : uint8_t {
    kOk,
    kNoFrame,      // first byte is not SOF (idle bus, peer absent)
    kBadVersion,
    kBadType,
    kBadLength,    // LEN > kMaxPayloadSize, or the buffer is shorter than the frame
    kBadCrc,
    kBadPadding,   // a byte behind the frame is not 0x00
};

// CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final XOR.
uint16_t Crc16(const uint8_t* data, size_t len);

// Writes header, payload and CRC, then pads with 0x00 up to kTransactionSize.
// Returns the frame length without padding, or 0 if frame.len > kMaxPayloadSize.
size_t EncodeFrame(const Frame& frame, uint8_t (&out)[kTransactionSize]);

// Checks SOF, version, length, CRC and padding, in an order that never reads past `size`.
// All bytes from the end of the frame to `size` must be 0x00: a flipped bit in LEN moves the place
// where the CRC is read, and the CRC alone does not catch that reliably.
// Callers must still check LEN against the opcode (kWireSize, or 0 for commands without payload).
// `out` is only written when the result is kOk.
DecodeResult DecodeFrame(const uint8_t* data, size_t size, Frame& out);

// Payload access for every payload type T of link_protocol.hpp.
// Put() sets frame.len and the payload bytes (reserved bytes = 0).
// Get() returns false and leaves `out` untouched if frame.len != kWireSize<T>.
template <typename T> void Put(Frame& frame, const T& value);
template <typename T> bool Get(const Frame& frame, T& out);

}  // namespace bekantx::link
