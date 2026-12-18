// CRC and framing against values that do not come from the code under test. The CRCs of the
// hand-written frames were calculated with Python's binascii.crc_hqx(data, 0xFFFF).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <iterator>
#include <cstring>
#include <memory>
#include <vector>

#include "payload_access.hpp"

using namespace protocol_test;

namespace {

Frame MakeFrame(FrameType type, uint8_t seq, uint8_t code, uint8_t arg) {
    Frame f;
    f.type = type;
    f.seq = seq;
    f.code = code;
    f.arg = arg;
    return f;
}

// Encoder and decoder are compared with the bytes separately, never with each other.
void CheckFrame(const Frame& frame, const std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> expected = bytes;
    expected.resize(kTransactionSize, 0x00);
    uint8_t wire[kTransactionSize];
    std::fill(std::begin(wire), std::end(wire), uint8_t{0xEE});
    CHECK(EncodeFrame(frame, wire) == bytes.size());
    CHECK(std::vector<uint8_t>(std::begin(wire), std::end(wire)) == expected);

    Frame out = Sentinel();
    REQUIRE(DecodeFrame(expected.data(), expected.size(), out) == DecodeResult::kOk);
    CHECK(std::memcmp(&out, &frame, sizeof out) == 0);
}

// Decodes from a heap buffer of exactly bytes.size(), so that ASan reports any read behind it, and
// checks that a failure leaves the output alone.
DecodeResult DecodeExact(const std::vector<uint8_t>& bytes) {
    // One byte in front: for an empty input the pointer is then one past the end, not a 1-byte block.
    const std::unique_ptr<uint8_t[]> heap(new uint8_t[bytes.size() + 1]);
    std::copy(bytes.begin(), bytes.end(), heap.get() + 1);
    Frame out = Sentinel();
    const Frame before = out;
    const DecodeResult result = DecodeFrame(heap.get() + 1, bytes.size(), out);
    if (result != DecodeResult::kOk) CHECK(std::memcmp(&out, &before, sizeof out) == 0);
    return result;
}

const std::vector<uint8_t> kMoveTo = {0xA5, 0x01, 0x10, 0x00, 0x44, 0x23, 0x00, 0x06,
                                      0x34, 0x12, 0x94, 0x11, 0x00, 0x00, 0x57, 0x72};

}  // namespace

TEST_CASE("CRC-16/CCITT-FALSE reference values") {
    const uint8_t check[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(Crc16(check, sizeof check) == 0x29B1);
    CHECK(Crc16(check, 0) == 0xFFFF);
    CHECK(Crc16(nullptr, 0) == 0xFFFF);
}

TEST_CASE("hand-written frames from the secondary") {
    Frame move = MakeFrame(FrameType::kRequest, 0x44, static_cast<uint8_t>(Opcode::kMoveToPosition), 0);
    Put(move, MoveToRequest{0x1234, 4500});
    CheckFrame(move, kMoveTo);

    Frame stop = MakeFrame(FrameType::kRequest, 0x07, static_cast<uint8_t>(Opcode::kStop), 0);
    Put(stop, StopRequest{0, 1});
    CheckFrame(stop, {0xA5, 0x01, 0x10, 0x00, 0x07, 0x22, 0x00, 0x03, 0x00, 0x00, 0x01, 0x9B, 0x6E});

    CheckFrame(MakeFrame(FrameType::kPoll, 0, static_cast<uint8_t>(Opcode::kPoll), 0),
               {0xA5, 0x01, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2C, 0x18});
}

TEST_CASE("hand-written frames from the primary") {
    Frame accepted = MakeFrame(FrameType::kResponse, 0x44, static_cast<uint8_t>(Status::kAccepted),
                               static_cast<uint8_t>(Opcode::kMoveToPosition));
    Put(accepted, MoveToResponse{4500});
    CheckFrame(accepted, {0xA5, 0x01, 0x20, 0x00, 0x44, 0x01, 0x23, 0x04, 0x94, 0x11, 0x00, 0x00, 0x12, 0xE4});

    Frame event = MakeFrame(FrameType::kEvent, 0, static_cast<uint8_t>(EventCode::kCollisionDetected), 0);
    Put(event, EventPayload{1});
    CheckFrame(event, {0xA5, 0x01, 0x30, 0x00, 0x00, 0x22, 0x00, 0x02, 0x01, 0x00, 0xE9, 0x42});

    CheckFrame(MakeFrame(FrameType::kIdle, 0, static_cast<uint8_t>(Status::kIdle), 0),
               {0xA5, 0x01, 0x40, 0x00, 0x00, 0x03, 0x00, 0x00, 0x48, 0x74});
}

TEST_CASE("every header byte and the largest payload survive") {
    Frame frame = MakeFrame(FrameType::kEvent, 0x22, 0x33, 0x44);
    frame.flags = 0x11;
    frame.len = kMaxPayloadSize;
    for (size_t i = 0; i < kMaxPayloadSize; ++i) frame.payload[i] = static_cast<uint8_t>(0x80 + i);
    uint8_t wire[kTransactionSize];
    REQUIRE(EncodeFrame(frame, wire) == kMaxFrameSize);
    CHECK(wire[3] == 0x11);
    Frame out = Sentinel();
    REQUIRE(DecodeFrame(wire, sizeof wire, out) == DecodeResult::kOk);
    CHECK(std::memcmp(&out, &frame, sizeof out) == 0);
}

TEST_CASE("a frame with too much payload is not sent, and neither is the previous one") {
    for (int len = static_cast<int>(kMaxPayloadSize) + 1; len <= 255; ++len) {
        Frame frame;
        frame.len = static_cast<uint8_t>(len);
        uint8_t wire[kTransactionSize];
        std::copy(kMoveTo.begin(), kMoveTo.end(), wire);
        CHECK(EncodeFrame(frame, wire) == 0);
        CHECK(std::all_of(std::begin(wire), std::end(wire), [](uint8_t b) { return b == 0; }));
    }
}

TEST_CASE("every decode result") {
    const auto with = [](size_t offset, uint8_t value) {
        std::vector<uint8_t> bytes = kMoveTo;
        bytes[offset] = value;
        return DecodeExact(bytes);
    };
    CHECK(DecodeExact(kMoveTo) == DecodeResult::kOk);
    CHECK(with(0, 0x00) == DecodeResult::kNoFrame);
    CHECK(with(0, 0xFF) == DecodeResult::kNoFrame);
    CHECK(with(1, 0x02) == DecodeResult::kBadVersion);
    CHECK(with(7, 55) == DecodeResult::kBadLength);
    CHECK(with(7, 255) == DecodeResult::kBadLength);
    CHECK(with(7, 7) == DecodeResult::kBadLength);  // one byte more than the buffer holds
    CHECK(with(10, 0x95) == DecodeResult::kBadCrc);
    CHECK(with(14, 0x56) == DecodeResult::kBadCrc);
    CHECK(with(15, 0x73) == DecodeResult::kBadCrc);

    // The frame alone, with the padding of a transaction, and with one wrong bit in each padding byte.
    for (size_t size = kMoveTo.size(); size <= kTransactionSize; ++size) {
        CAPTURE(size);
        std::vector<uint8_t> padded = kMoveTo;
        padded.resize(size, 0x00);
        CHECK(DecodeExact(padded) == DecodeResult::kOk);
        if (size == kMoveTo.size()) continue;
        padded.back() = 0x01;
        CHECK(DecodeExact(padded) == DecodeResult::kBadPadding);
        padded.back() = 0x80;
        padded.resize(kTransactionSize, 0x00);
        CHECK(DecodeExact(padded) == DecodeResult::kBadPadding);
    }

    // One byte more than the protocol allows, in a buffer that holds it and with a CRC that fits.
    std::vector<uint8_t> too_long(65, 0x00);
    std::copy(kMoveTo.begin(), kMoveTo.begin() + 7, too_long.begin());
    too_long[7] = 55;
    const uint16_t crc = Crc16(too_long.data(), 63);
    too_long[63] = static_cast<uint8_t>(crc & 0xFF);
    too_long[64] = static_cast<uint8_t>(crc >> 8);
    CHECK(DecodeExact(too_long) == DecodeResult::kBadLength);

    // Only the five documented types, also when the CRC fits.
    for (int type = 0; type <= 255; ++type) {
        CAPTURE(type);
        uint8_t wire[kTransactionSize];
        const size_t n = EncodeFrame(MakeFrame(static_cast<FrameType>(type), 1, 2, 3), wire);
        const bool known = type == 0x10 || type == 0x11 || type == 0x20 || type == 0x30 || type == 0x40;
        CHECK(DecodeExact({wire, wire + n}) == (known ? DecodeResult::kOk : DecodeResult::kBadType));
    }
}

TEST_CASE("no read behind a short buffer") {
    std::vector<uint8_t> frame = kMoveTo;
    SUBCASE("truncated frame") {}
    SUBCASE("largest frame") {
        Frame f;
        f.len = kMaxPayloadSize;
        uint8_t wire[kTransactionSize];
        EncodeFrame(f, wire);
        frame.assign(std::begin(wire), std::end(wire));
    }
    for (size_t size = 0; size < frame.size(); ++size) {
        CAPTURE(size);
        const std::vector<uint8_t> part(frame.begin(), frame.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK(DecodeExact(part) == (size == 0 ? DecodeResult::kNoFrame : DecodeResult::kBadLength));
    }
    CHECK(DecodeExact(frame) == DecodeResult::kOk);
    Frame out;
    CHECK(DecodeFrame(nullptr, 0, out) == DecodeResult::kNoFrame);
}
