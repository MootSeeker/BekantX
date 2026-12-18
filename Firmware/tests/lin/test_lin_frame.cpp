#include <doctest/doctest.h>

#include <vector>

#include "lin/bekant_protocol.hpp"
#include "lin/lin_frame.hpp"

using namespace bekantx::lin;

TEST_CASE("protected identifiers match the LIN identifier table") {
    CHECK(ProtectedId(0x3D) == 0x7D);  // reference value of the protocol document
    CHECK(ProtectedId(0x3C) == 0x3C);
    CHECK(ProtectedId(0x00) == 0x80);
    CHECK(ProtectedId(1) == 0xC1);
    CHECK(ProtectedId(8) == 0x08);
    CHECK(ProtectedId(9) == 0x49);
    CHECK(ProtectedId(16) == 0x50);
    CHECK(ProtectedId(17) == 0x11);
    CHECK(ProtectedId(18) == 0x92);
}

TEST_CASE("checksum adds the carry back") {
    // Example of the LIN 2.1 specification: 0x4A + 0x55 + 0x93 + 0xE5 -> 0x19, inverted 0xE6.
    const uint8_t data[] = {0x4A, 0x55, 0x93, 0xE5};
    CHECK(ClassicChecksum(data, 4) == 0xE6);
    // Enhanced is the same sum with the identifier in front.
    CHECK(EnhancedChecksum(0x4A, data + 1, 3) == 0xE6);
    CHECK(ClassicChecksum(data, 0) == 0xFF);
}

TEST_CASE("diagnostic frames use the classic, runtime frames the enhanced checksum") {
    const uint8_t zeros[] = {0, 0, 0};
    const Frame heartbeat = BuildWrite(kNodeHeartbeat, zeros, 3);
    CHECK(heartbeat.size == 5);
    CHECK(heartbeat.bytes[0] == 0x11);
    CHECK(heartbeat.bytes[4] == 0xEE);  // inverted PID

    const uint8_t announce[] = {0xFF, 0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const Frame diag = BuildWrite(kNodeDiagRequest, announce, 8);
    CHECK(diag.size == 10);
    CHECK(diag.bytes[0] == 0x3C);
    CHECK(diag.bytes[9] == 0xF8);  // 7 x 0xFF vanish in the carry: inverted 0x07
}

TEST_CASE("a read is the header alone and an oversized write is refused") {
    const Frame read = BuildRead(kNodeDiagAnswer);
    CHECK(read.size == 1);
    CHECK(read.bytes[0] == 0x7D);
    const uint8_t data[9] = {};
    CHECK(BuildWrite(kNodeDiagRequest, data, 9).size == 0);
}

TEST_CASE("a correct answer is accepted") {
    const uint8_t raw[] = {0xD0, 0x07, 0x02, 0x1E};  // 0x08 + 0xD0 + 0x07 + 0x02 = 0xE1, inverted 0x1E
    uint8_t out[3] = {};
    CHECK(ParseAnswer(kNodeMotorLeft, raw, 4, out, 3) == ParseResult::kOk);
    CHECK(out[0] == 0xD0);
    CHECK(out[1] == 0x07);
    CHECK(out[2] == 0x02);
}

TEST_CASE("an answer with a wrong length or checksum is rejected") {
    const uint8_t payload[] = {0xD0, 0x07, 0x02};
    std::vector<uint8_t> raw(payload, payload + 3);
    raw.push_back(EnhancedChecksum(0x08, payload, 3));
    uint8_t out[3] = {1, 2, 3};

    SUBCASE("nothing received") {
        CHECK(ParseAnswer(kNodeMotorLeft, raw.data(), 0, out, 3) == ParseResult::kNoAnswer);
    }
    SUBCASE("too short") {
        CHECK(ParseAnswer(kNodeMotorLeft, raw.data(), 3, out, 3) == ParseResult::kBadLength);
    }
    SUBCASE("too long") {
        raw.push_back(0);
        CHECK(ParseAnswer(kNodeMotorLeft, raw.data(), raw.size(), out, 3) == ParseResult::kBadLength);
    }
    SUBCASE("every single bit error") {
        for (size_t bit = 0; bit < raw.size() * 8; ++bit) {
            std::vector<uint8_t> bad = raw;
            bad[bit / 8] = static_cast<uint8_t>(bad[bit / 8] ^ (1U << (bit % 8)));
            CAPTURE(bit);
            CHECK(ParseAnswer(kNodeMotorLeft, bad.data(), bad.size(), out, 3) == ParseResult::kBadChecksum);
        }
    }
    SUBCASE("answer of the other motor") {
        CHECK(ParseAnswer(kNodeMotorRight, raw.data(), raw.size(), out, 3) == ParseResult::kBadChecksum);
    }
    SUBCASE("classic checksum on a runtime frame") {
        raw[3] = ClassicChecksum(payload, 3);
        CHECK(ParseAnswer(kNodeMotorLeft, raw.data(), raw.size(), out, 3) == ParseResult::kBadChecksum);
    }
    CHECK(out[0] == 1);  // rejected data must not leak out
    CHECK(out[1] == 2);
    CHECK(out[2] == 3);
}

TEST_CASE("only the documented state bytes are known") {
    CHECK(DecodeMotorState(0x00) == MotorState::kIdle);
    CHECK(DecodeMotorState(0x01) == MotorState::kCalibrated);
    CHECK(DecodeMotorState(0x02) == MotorState::kMoving);
    CHECK(DecodeMotorState(0x03) == MotorState::kMovingSlow);
    CHECK(DecodeMotorState(0x04) == MotorState::kCalibrating);
    CHECK(DecodeMotorState(0xA5) == MotorState::kLimitA);
    CHECK(DecodeMotorState(0x25) == MotorState::kLimitB);
    CHECK(DecodeMotorState(0x62) == MotorState::kBlocked);
    CHECK(DecodeMotorState(0x65) == MotorState::kError);
    int known = 0;
    for (int raw = 0; raw < 256; ++raw) {
        known += DecodeMotorState(static_cast<uint8_t>(raw)) != MotorState::kUnknown ? 1 : 0;
    }
    CHECK(known == 9);
}
