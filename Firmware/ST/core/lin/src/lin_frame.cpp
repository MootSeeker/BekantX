#include "lin/lin_frame.hpp"

#include "lin/bekant_protocol.hpp"

namespace bekantx::lin {
namespace {

constexpr uint8_t kIdMask = 0x3F;

uint8_t InvertedSum(uint32_t sum, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        sum += data[i];
        if (sum > 0xFFU) {
            sum -= 0xFFU;  // end-around carry
        }
    }
    return static_cast<uint8_t>(~sum & 0xFFU);
}

}  // namespace

uint8_t ProtectedId(uint8_t id) {
    const uint32_t v = id & kIdMask;
    const uint32_t p0 = (v ^ (v >> 1U) ^ (v >> 2U) ^ (v >> 4U)) & 1U;
    const uint32_t p1 = ~((v >> 1U) ^ (v >> 3U) ^ (v >> 4U) ^ (v >> 5U)) & 1U;
    return static_cast<uint8_t>(v | (p0 << 6U) | (p1 << 7U));
}

uint8_t ClassicChecksum(const uint8_t* data, size_t len) { return InvertedSum(0, data, len); }

uint8_t EnhancedChecksum(uint8_t pid, const uint8_t* data, size_t len) { return InvertedSum(pid, data, len); }

uint8_t ChecksumFor(uint8_t id, const uint8_t* data, size_t len) {
    const bool diagnostic = id == kNodeDiagRequest || id == kNodeDiagAnswer;
    return diagnostic ? ClassicChecksum(data, len) : EnhancedChecksum(ProtectedId(id), data, len);
}

Frame BuildWrite(uint8_t id, const uint8_t* data, size_t len) {
    Frame frame;
    if (len > kMaxData) {
        return frame;
    }
    frame.bytes[0] = ProtectedId(id);
    for (size_t i = 0; i < len; ++i) {
        frame.bytes[i + 1] = data[i];
    }
    frame.bytes[len + 1] = ChecksumFor(id, data, len);
    frame.size = len + 2;
    return frame;
}

Frame BuildRead(uint8_t id) {
    Frame frame;
    frame.bytes[0] = ProtectedId(id);
    frame.size = 1;
    return frame;
}

ParseResult ParseAnswer(uint8_t id, const uint8_t* raw, size_t raw_len, uint8_t* out, size_t expected) {
    if (raw_len == 0) {
        return ParseResult::kNoAnswer;
    }
    if (raw_len != expected + 1) {
        return ParseResult::kBadLength;
    }
    if (raw[expected] != ChecksumFor(id, raw, expected)) {
        return ParseResult::kBadChecksum;
    }
    for (size_t i = 0; i < expected; ++i) {
        out[i] = raw[i];
    }
    return ParseResult::kOk;
}

}  // namespace bekantx::lin
