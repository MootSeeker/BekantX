// Payload encoding against bytes written by hand from sections 11 and 13.2 of Docs/inter-controller-protocol.md.
#include <doctest/doctest.h>

#include <algorithm>
#include <iterator>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

#include "payload_access.hpp"

using namespace protocol_test;

namespace {

int g_types_checked = 0;

// `wire` is what Put must produce, `received` what Get must understand (differs in reserved bytes).
template <int N, typename T>
void CheckWire(const T& value, const std::vector<uint8_t>& wire, const std::vector<uint8_t>& received) {
    ++g_types_checked;
    CAPTURE(wire.size());
    REQUIRE(wire.size() == kWireSize<T>);
    REQUIRE(received.size() == wire.size());

    Frame frame = Sentinel();
    Put(frame, value);
    CHECK(frame.len == wire.size());
    for (size_t i = 0; i < wire.size(); ++i) {
        CAPTURE(i);
        CHECK(static_cast<int>(frame.payload[i]) == static_cast<int>(wire[i]));
    }
    CHECK(std::all_of(frame.payload + wire.size(), std::end(frame.payload), [](uint8_t b) { return b == 0xEE; }));

    Frame in = Sentinel();
    in.len = static_cast<uint8_t>(received.size());
    std::copy(received.begin(), received.end(), in.payload);
    T out{};
    REQUIRE(Get(in, out));
    CHECK(FieldsOf<N>(out) == FieldsOf<N>(value));
}

template <int N, typename T> void CheckWire(const T& value, const std::vector<uint8_t>& wire) {
    CheckWire<N>(value, wire, wire);
}

}  // namespace

TEST_CASE("every payload has the documented wire layout") {
    // Every byte of a field differs from its neighbours, so a swapped byte or field shows up.
    g_types_checked = 0;

    CheckWire<1>(EventPayload{0x0201}, {0x01, 0x02});
    CheckWire<1>(PingPayload{0x04030201u}, {0x01, 0x02, 0x03, 0x04});
    CheckWire<5>(ProtocolInfo{0x11, 0x12, 0x13, 0x14, 0x15}, {0x11, 0x12, 0x13, 0x14, 0x15, 0x00, 0x00},
                 {0x11, 0x12, 0x13, 0x14, 0x15, 0xAA, 0xBB});
    CheckWire<8>(StatusSummary{0x01, 0x02, 0x03, 0x04, 0x0605, 0x0807, 0x0C0B0A09, -2},
                 {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0xFE, 0xFF, 0xFF, 0xFF});
    CheckWire<7>(ExtendedStatus{0x04030201, 0x08070605, 0x0A09, 0x0C0B, 0x0E0D, 0x100F, 0x14131211},
                 {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
                  0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
    CheckWire<4>(FaultInfo{0x0201, 0x0403, 0x0605, 0x0807}, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08});
    CheckWire<1>(ClearFaultsRequest{0x0201}, {0x01, 0x02});
    CheckWire<1>(ClearFaultsResponse{0x0201}, {0x01, 0x02});

    CheckWire<2>(AcquireLeaseRequest{0x0201, 0x06050403u}, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
    CheckWire<3>(AcquireLeaseResponse{0x0201, 0x0403, 0x08070605u}, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08});
    CheckWire<1>(LeasePayload{0x0201}, {0x01, 0x02});
    CheckWire<2>(KeepaliveResponse{0x0201, 0x0403}, {0x01, 0x02, 0x03, 0x04});

    CheckWire<1>(MoveResponse{0x02}, {0x02});
    CheckWire<2>(StopRequest{0x0201, 0x03}, {0x01, 0x02, 0x03});
    CheckWire<1>(StopResponse{0x01}, {0x01});
    CheckWire<2>(MoveToRequest{0x0201, 0x06050403}, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
    CheckWire<2>(MoveToRequest{0x0201, -300}, {0x01, 0x02, 0xD4, 0xFE, 0xFF, 0xFF});
    --g_types_checked;  // second value of the same type
    CheckWire<1>(MoveToResponse{0x04030201}, {0x01, 0x02, 0x03, 0x04});
    CheckWire<4>(PositionInfo{0x04030201, 0x08070605, 0x09, 0x0A},
                 {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A});
    CheckWire<2>(CalibrateRequest{0x0201, 0x03}, {0x01, 0x02, 0x03});
    CheckWire<1>(CalibrateResponse{0x02}, {0x02});

    CheckWire<2>(MemoryList{0x04, 0x0F}, {0x04, 0x0F, 0x00, 0x00}, {0x04, 0x0F, 0xAA, 0xBB});
    CheckWire<1>(MemorySlotRequest{0x03}, {0x03});
    CheckWire<3>(MemoryReadResponse{0x01, 0x02, 0x08070605}, {0x01, 0x02, 0x00, 0x00, 0x05, 0x06, 0x07, 0x08},
                 {0x01, 0x02, 0xAA, 0xBB, 0x05, 0x06, 0x07, 0x08});
    CheckWire<3>(MemoryWriteRequest{0x01, 0x02, 0x08070605}, {0x01, 0x02, 0x00, 0x00, 0x05, 0x06, 0x07, 0x08},
                 {0x01, 0x02, 0xAA, 0xBB, 0x05, 0x06, 0x07, 0x08});
    CheckWire<2>(MemoryValidResponse{0x01, 0x02}, {0x01, 0x02});
    CheckWire<2>(MemoryRecallRequest{0x0201, 0x03}, {0x01, 0x02, 0x03});
    CheckWire<2>(MemoryRecallResponse{0x01, 0x05040302}, {0x01, 0x02, 0x03, 0x04, 0x05});

    CHECK(g_types_checked == kPayloadTypes);
}

TEST_CASE("every payload survives a round trip through a frame, including extreme values") {
    std::mt19937 rng(0xBE4A);
    int types = 0;
    ForEachPayload([&](auto zero, auto count) {
        using T = decltype(zero);
        constexpr int kFields = decltype(count)::value;
        ++types;

        const auto round_trip = [](const T& value) {
            Frame frame;
            frame.type = FrameType::kResponse;
            frame.seq = 0x7F;
            Put(frame, value);
            uint8_t wire[kTransactionSize];
            REQUIRE(EncodeFrame(frame, wire) == kHeaderSize + kWireSize<T> + kCrcSize);
            Frame received = Sentinel();
            REQUIRE(DecodeFrame(wire, sizeof wire, received) == DecodeResult::kOk);
            T out{};
            REQUIRE(Get(received, out));
            CHECK(FieldsOf<kFields>(out) == FieldsOf<kFields>(value));
        };
        // int32 fields: INT32_MIN / INT32_MAX; unsigned fields: 0 / 0xFF, 0xFFFF, 0xFFFFFFFF.
        round_trip(Build<kFields, T>([](auto f) { return std::numeric_limits<decltype(f)>::min(); }));
        round_trip(Build<kFields, T>([](auto f) { return std::numeric_limits<decltype(f)>::max(); }));
        round_trip(Build<kFields, T>([](auto) { return -1; }));
        for (int i = 0; i < 200; ++i) round_trip(Build<kFields, T>([&rng](auto) { return rng(); }));
    });
    CHECK(types == kPayloadTypes);
}

TEST_CASE("a payload of any other length is refused and the output stays untouched") {
    ForEachPayload([](auto zero, auto count) {
        using T = decltype(zero);
        constexpr int kFields = decltype(count)::value;
        const T before = Build<kFields, T>([](auto) { return 0x5A5A5A5A; });
        for (int len = 0; len <= 255; ++len) {
            if (len == kWireSize<T>) continue;
            CAPTURE(len);
            Frame frame;
            frame.len = static_cast<uint8_t>(len);
            T out = before;
            CHECK_FALSE(Get(frame, out));
            CHECK(FieldsOf<kFields>(out) == FieldsOf<kFields>(before));
        }
    });
}
