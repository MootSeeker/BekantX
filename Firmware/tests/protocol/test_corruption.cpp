// Corrupted and random input: nothing that was not sent may be taken for a command (VC-007).
#include <doctest/doctest.h>

#include <algorithm>
#include <iterator>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

#include "payload_access.hpp"

using namespace protocol_test;

namespace {

constexpr size_t kLenOffset = 7;

// Second implementation of the CRC with another algorithm (byte-parallel form), so that the fuzz test
// does not compare the codec with itself.
uint16_t ReferenceCrc(const uint8_t* data, size_t len) {
    unsigned crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        unsigned x = ((crc >> 8) ^ data[i]) & 0xFFu;
        x ^= x >> 4;
        crc = ((crc << 8) ^ (x << 12) ^ (x << 5) ^ x) & 0xFFFFu;
    }
    return static_cast<uint16_t>(crc);
}

DecodeResult ReferenceResult(const std::vector<uint8_t>& b) {
    if (b.empty() || b[0] != 0xA5) return DecodeResult::kNoFrame;
    if (b.size() < 8) return DecodeResult::kBadLength;
    if (b[1] != 0x01) return DecodeResult::kBadVersion;
    if (b[2] != 0x10 && b[2] != 0x11 && b[2] != 0x20 && b[2] != 0x30 && b[2] != 0x40) return DecodeResult::kBadType;
    if (b[7] > 54 || b.size() < 10u + b[7]) return DecodeResult::kBadLength;
    const uint16_t crc = ReferenceCrc(b.data(), 8u + b[7]);
    const bool good = b[8u + b[7]] == (crc & 0xFF) && b[9u + b[7]] == (crc >> 8);
    if (!good) return DecodeResult::kBadCrc;
    for (size_t i = 10u + b[7]; i < b.size(); ++i) {
        if (b[i] != 0) return DecodeResult::kBadPadding;
    }
    return DecodeResult::kOk;
}

std::vector<uint8_t> Encode(const Frame& frame) {
    uint8_t wire[kTransactionSize];
    EncodeFrame(frame, wire);
    return {std::begin(wire), std::end(wire)};
}

Frame MoveTo(uint8_t seq, uint16_t lease, int32_t target) {
    Frame f;
    f.type = FrameType::kRequest;
    f.seq = seq;
    f.code = static_cast<uint8_t>(Opcode::kMoveToPosition);
    Put(f, MoveToRequest{lease, target});
    return f;
}

void Flip(std::vector<uint8_t>& bytes, size_t bit) {
    bytes[bit / 8] = static_cast<uint8_t>(bytes[bit / 8] ^ (1u << (bit % 8)));
}

}  // namespace

TEST_CASE("200000 random and mutated frames behave like the reference decoder") {
    std::mt19937 rng(20261217);
    const auto below = [&rng](unsigned n) { return static_cast<unsigned>(rng() % n); };
    const uint8_t types[] = {0x10, 0x11, 0x20, 0x30, 0x40};
    int seen[7] = {};
    int mismatches = 0;
    int touched = 0;
    int wrong_content = 0;

    for (int i = 0; i < 200000; ++i) {
        std::vector<uint8_t> bytes(below(80));
        for (uint8_t& b : bytes) b = static_cast<uint8_t>(rng());
        if (i % 2 == 0) {
            // Random bytes behind a correct start: otherwise nearly all of them fail at the first byte.
            const unsigned depth = below(4);
            if (depth > 0 && !bytes.empty()) bytes[0] = 0xA5;
            if (depth > 1 && bytes.size() > 1) bytes[1] = 0x01;
            if (depth > 2 && bytes.size() > 2) bytes[2] = types[below(5)];
        } else {
            Frame f;
            f.type = static_cast<FrameType>(types[below(5)]);
            f.seq = static_cast<uint8_t>(rng());
            f.code = static_cast<uint8_t>(rng());
            f.len = static_cast<uint8_t>(below(55));
            for (uint8_t& b : f.payload) b = static_cast<uint8_t>(rng());
            bytes = Encode(f);
            // 0 to 3 damaged bytes in the used part, then sometimes a cut or a lost byte.
            for (unsigned n = below(4); n > 0; --n) bytes[below(10u + f.len)] = static_cast<uint8_t>(rng());
            if (below(8) == 0) bytes[below(64)] = static_cast<uint8_t>(rng());  // anywhere, also in the padding
            if (below(4) == 0) bytes.resize(below(65));
            if (below(8) == 0 && !bytes.empty()) bytes.erase(bytes.begin() + below(static_cast<unsigned>(bytes.size())));
        }

        const std::unique_ptr<uint8_t[]> heap(new uint8_t[bytes.size() + 1]);
        std::copy(bytes.begin(), bytes.end(), heap.get() + 1);
        Frame out = Sentinel();
        const Frame before = out;
        const DecodeResult result = DecodeFrame(heap.get() + 1, bytes.size(), out);

        ++seen[static_cast<int>(result)];
        if (result != ReferenceResult(bytes)) ++mismatches;
        if (result != DecodeResult::kOk) {
            if (std::memcmp(&out, &before, sizeof out) != 0) ++touched;
        } else {
            // An accepted frame must be exactly what the bytes say.
            const std::vector<uint8_t> again = Encode(out);
            if (!std::equal(again.begin(), again.begin() + 10 + out.len, bytes.begin())) ++wrong_content;
        }
        // Whatever arrives, reading any payload type from it is safe.
        ForEachPayload([&out](auto value, auto) { (void)Get(out, value); });
    }

    CHECK(mismatches == 0);
    CHECK(touched == 0);
    CHECK(wrong_content == 0);
    for (int i = 0; i < 7; ++i) {
        CAPTURE(i);
        CHECK(seen[i] > 1000);
    }
}

// Outside LEN the CRC guarantees this for every frame, in the padding the check for zeros does. For LEN
// see the next test.
TEST_CASE("a single flipped bit is always rejected") {
    std::mt19937 rng(4711);
    int accepted = 0;
    int flips = 0;
    ForEachPayload([&](auto zero, auto count) {
        using T = decltype(zero);
        for (int i = 0; i < 50; ++i) {
            Frame f;
            f.type = i % 2 == 0 ? FrameType::kRequest : FrameType::kResponse;
            f.seq = static_cast<uint8_t>(rng());
            f.code = static_cast<uint8_t>(rng());
            Put(f, Build<decltype(count)::value, T>([&rng](auto) { return rng(); }));
            const std::vector<uint8_t> good = Encode(f);
            for (size_t bit = 0; bit < 8 * kTransactionSize; ++bit) {
                std::vector<uint8_t> bad = good;
                Flip(bad, bit);
                Frame out;
                ++flips;
                if (DecodeFrame(bad.data(), bad.size(), out) == DecodeResult::kOk) ++accepted;
            }
        }
    });
    CHECK(flips > 100000);
    CHECK(accepted == 0);
}

// A flip in LEN moves the place where the CRC is read, so the CRC alone cannot promise to catch it:
// about 1 in 65536 payloads looks like a shorter valid frame. The bytes left over behind that frame
// give it away, and the fixed payload length per opcode is one more barrier.
TEST_CASE("a flipped LEN bit that fools the CRC is stopped by the padding and by the payload length") {
    Frame header_only = MoveTo(0x44, 0x1234, 0);
    header_only.len = 2;
    const std::vector<uint8_t> shorter = Encode(header_only);
    // Plant the CRC of the shorter frame in the target position.
    const int32_t target = shorter[10] | (shorter[11] << 8);
    std::vector<uint8_t> wire = Encode(MoveTo(0x44, 0x1234, target));
    wire[kLenOffset] ^= 0x04;  // 6 -> 2

    Frame out;
    CHECK(DecodeFrame(wire.data(), wire.size(), out) == DecodeResult::kBadPadding);
    // Without the bytes behind it, the frame is valid in itself.
    REQUIRE(DecodeFrame(wire.data(), kHeaderSize + 2 + kCrcSize, out) == DecodeResult::kOk);
    CHECK(out.code == static_cast<uint8_t>(Opcode::kMoveToPosition));
    MoveToRequest request{};
    CHECK_FALSE(Get(out, request));
}

TEST_CASE("no damage of up to two bits turns a motion request into another valid one") {
    std::mt19937 rng(99);
    int survivors = 0;
    for (int i = 0; i < 3; ++i) {
        const std::vector<uint8_t> good =
            Encode(MoveTo(static_cast<uint8_t>(rng()), static_cast<uint16_t>(rng()), static_cast<int32_t>(rng() % 6500)));
        const size_t bits = 8 * kTransactionSize;
        for (size_t a = 0; a < bits; ++a) {
            for (size_t b = a; b < bits; ++b) {
                std::vector<uint8_t> bad = good;
                Flip(bad, a);
                if (b != a) Flip(bad, b);
                Frame out;
                MoveToRequest request{};
                if (DecodeFrame(bad.data(), bad.size(), out) == DecodeResult::kOk && Get(out, request)) ++survivors;
            }
        }
    }
    CHECK(survivors == 0);
}
