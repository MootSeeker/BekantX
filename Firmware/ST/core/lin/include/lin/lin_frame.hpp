// LIN framing: protected identifier, checksums, frame build and parse. Break and sync are added by
// port::ILinPort.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace bekantx::lin {

inline constexpr size_t kMaxData = 8;
inline constexpr size_t kMaxFrame = kMaxData + 2;  // protected identifier + data + checksum

struct Frame {
    std::array<uint8_t, kMaxFrame> bytes{};
    size_t size = 0;
};

enum class ParseResult : uint8_t { kOk, kNoAnswer, kBadLength, kBadChecksum };

// Adds the two parity bits. `id` is taken modulo 64.
uint8_t ProtectedId(uint8_t id);

// LIN sum with end-around carry, inverted. Classic covers the data only, enhanced also the PID.
uint8_t ClassicChecksum(const uint8_t* data, size_t len);
uint8_t EnhancedChecksum(uint8_t pid, const uint8_t* data, size_t len);

// The checksum a frame with this identifier carries: classic for diagnostics, enhanced otherwise.
uint8_t ChecksumFor(uint8_t id, const uint8_t* data, size_t len);

// Header, data and checksum. The frame is empty (size 0) if len > kMaxData.
Frame BuildWrite(uint8_t id, const uint8_t* data, size_t len);
// Header only, a slave supplies the rest.
Frame BuildRead(uint8_t id);

// Checks the raw answer (data + checksum) to a read of `id`. Exactly `expected` data bytes are
// required. `out` is written only when the result is kOk.
ParseResult ParseAnswer(uint8_t id, const uint8_t* raw, size_t raw_len, uint8_t* out, size_t expected);

}  // namespace bekantx::lin
