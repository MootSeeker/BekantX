// Generic access to the payload structs, independent of the field lists in the codec.
#pragma once

#include <cstdint>
#include <limits>
#include <tuple>

#include "bekantx/link_codec.hpp"

namespace protocol_test {

using namespace bekantx::link;

// All fields as a tuple. N is the number of members: structured bindings do not compile with any
// other number, so a field can neither be forgotten here nor be added to a struct unnoticed.
template <int N, typename T> auto FieldsOf(const T& v) {
    if constexpr (N == 1) { const auto& [a] = v; return std::make_tuple(a); }
    if constexpr (N == 2) { const auto& [a, b] = v; return std::make_tuple(a, b); }
    if constexpr (N == 3) { const auto& [a, b, c] = v; return std::make_tuple(a, b, c); }
    if constexpr (N == 4) { const auto& [a, b, c, d] = v; return std::make_tuple(a, b, c, d); }
    if constexpr (N == 5) { const auto& [a, b, c, d, e] = v; return std::make_tuple(a, b, c, d, e); }
    if constexpr (N == 7) { const auto& [a, b, c, d, e, f, g] = v; return std::make_tuple(a, b, c, d, e, f, g); }
    if constexpr (N == 8) { const auto& [a, b, c, d, e, f, g, h] = v; return std::make_tuple(a, b, c, d, e, f, g, h); }
}

// Builds a T from next(V{}) per field.
template <int N, typename T, typename Next> T Build(Next&& next) {
    return std::apply([&](auto... f) { return T{static_cast<decltype(f)>(next(f))...}; }, FieldsOf<N>(T{}));
}

// Calls fn(T{}, std::integral_constant<int, member count>) for every payload type.
template <typename Fn> void ForEachPayload(Fn&& fn) {
    const auto one = [&fn](auto value, auto count) { fn(value, count); };
    one(EventPayload{}, std::integral_constant<int, 1>{});
    one(PingPayload{}, std::integral_constant<int, 1>{});
    one(ProtocolInfo{}, std::integral_constant<int, 5>{});
    one(StatusSummary{}, std::integral_constant<int, 8>{});
    one(ExtendedStatus{}, std::integral_constant<int, 7>{});
    one(FaultInfo{}, std::integral_constant<int, 4>{});
    one(ClearFaultsRequest{}, std::integral_constant<int, 1>{});
    one(ClearFaultsResponse{}, std::integral_constant<int, 1>{});
    one(AcquireLeaseRequest{}, std::integral_constant<int, 2>{});
    one(AcquireLeaseResponse{}, std::integral_constant<int, 3>{});
    one(LeasePayload{}, std::integral_constant<int, 1>{});
    one(KeepaliveResponse{}, std::integral_constant<int, 2>{});
    one(MoveResponse{}, std::integral_constant<int, 1>{});
    one(StopRequest{}, std::integral_constant<int, 2>{});
    one(StopResponse{}, std::integral_constant<int, 1>{});
    one(MoveToRequest{}, std::integral_constant<int, 2>{});
    one(MoveToResponse{}, std::integral_constant<int, 1>{});
    one(PositionInfo{}, std::integral_constant<int, 4>{});
    one(CalibrateRequest{}, std::integral_constant<int, 2>{});
    one(CalibrateResponse{}, std::integral_constant<int, 1>{});
    one(MemoryList{}, std::integral_constant<int, 2>{});
    one(MemorySlotRequest{}, std::integral_constant<int, 1>{});
    one(MemoryReadResponse{}, std::integral_constant<int, 3>{});
    one(MemoryWriteRequest{}, std::integral_constant<int, 3>{});
    one(MemoryValidResponse{}, std::integral_constant<int, 2>{});
    one(MemoryRecallRequest{}, std::integral_constant<int, 2>{});
    one(MemoryRecallResponse{}, std::integral_constant<int, 2>{});
}
inline constexpr int kPayloadTypes = 27;

// A frame no decoder would produce, to see whether a failed call touched its output.
inline Frame Sentinel() {
    Frame f;
    f.type = static_cast<FrameType>(0xEE);
    f.flags = f.seq = f.code = f.arg = f.len = 0xEE;
    for (uint8_t& b : f.payload) b = 0xEE;
    return f;
}

// Frame consists of bytes only, so there is no padding to compare.
static_assert(sizeof(Frame) == 6 + kMaxPayloadSize);

}  // namespace protocol_test
