#include "bekantx/link_codec.hpp"

#include <algorithm>

namespace bekantx::link {
namespace {

// Header offsets, section 4.1 of the protocol document.
constexpr size_t kOffSof = 0;
constexpr size_t kOffVersion = 1;
constexpr size_t kOffType = 2;
constexpr size_t kOffFlags = 3;
constexpr size_t kOffSeq = 4;
constexpr size_t kOffCode = 5;
constexpr size_t kOffArg = 6;
constexpr size_t kOffLen = 7;
static_assert(kOffLen + 1 == kHeaderSize);

constexpr uint8_t Byte(uint32_t value, unsigned index) {
    return static_cast<uint8_t>((value >> (8u * index)) & 0xFFu);
}

bool IsKnownType(uint8_t type) {
    switch (static_cast<FrameType>(type)) {
        case FrameType::kRequest:
        case FrameType::kPoll:
        case FrameType::kResponse:
        case FrameType::kEvent:
        case FrameType::kIdle:
            return true;
    }
    return false;
}

// The three classes below share one interface, so that each payload has exactly one field list
// (Transfer) and its encoder, decoder and size check cannot drift apart.

class Writer {
public:
    explicit Writer(uint8_t* out) : out_(out) {}
    void Field(uint8_t v) { Put(v, 1); }
    void Field(uint16_t v) { Put(v, 2); }
    void Field(uint32_t v) { Put(v, 4); }
    void Field(int32_t v) { Put(static_cast<uint32_t>(v), 4); }
    void Reserved(unsigned count) { Put(0, count); }

private:
    void Put(uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i) *out_++ = Byte(value, i);
    }
    uint8_t* out_;
};

class Reader {
public:
    explicit Reader(const uint8_t* in) : in_(in) {}
    void Field(uint8_t& v) { v = static_cast<uint8_t>(Take(1)); }
    void Field(uint16_t& v) { v = static_cast<uint16_t>(Take(2)); }
    void Field(uint32_t& v) { v = Take(4); }
    // Out-of-range conversion is implementation-defined before C++20; GCC and Clang wrap modulo 2^32.
    void Field(int32_t& v) { v = static_cast<int32_t>(Take(4)); }
    void Reserved(unsigned count) { in_ += count; }

private:
    uint32_t Take(unsigned count) {
        uint32_t value = 0;
        for (unsigned i = 0; i < count; ++i) value |= static_cast<uint32_t>(*in_++) << (8u * i);
        return value;
    }
    const uint8_t* in_;
};

class Counter {
public:
    template <typename V> constexpr void Field(const V&) { size_ += sizeof(V); }
    constexpr void Reserved(unsigned count) { size_ += count; }
    constexpr size_t Size() const { return size_; }

private:
    size_t size_ = 0;
};

template <typename Io, typename... V> constexpr void Fields(Io& io, V&... fields) { (io.Field(fields), ...); }

// Field lists in wire order, sections 11 and 13.2 of the protocol document.
template <typename Io> constexpr void Transfer(Io& io, EventPayload& p) { Fields(io, p.fault_code); }
template <typename Io> constexpr void Transfer(Io& io, PingPayload& p) { Fields(io, p.nonce); }
template <typename Io> constexpr void Transfer(Io& io, ProtocolInfo& p) {
    Fields(io, p.major, p.minor, p.max_frame_size, p.caps0, p.caps1);
    io.Reserved(2);
}
template <typename Io> constexpr void Transfer(Io& io, StatusSummary& p) {
    Fields(io, p.system_state, p.motion_state, p.calibration_state, p.limit_flags, p.fault_flags, p.event_counter,
           p.current_position, p.target_position);
}
template <typename Io> constexpr void Transfer(Io& io, ExtendedStatus& p) {
    Fields(io, p.lower_limit, p.upper_limit, p.supply_mv, p.transport_error_count, p.last_fault_code, p.status_flags,
           p.lower_limit_height);
}
template <typename Io> constexpr void Transfer(Io& io, FaultInfo& p) {
    Fields(io, p.active, p.latched, p.last_fault_code, p.last_event_code);
}
template <typename Io> constexpr void Transfer(Io& io, ClearFaultsRequest& p) { Fields(io, p.clear_mask); }
template <typename Io> constexpr void Transfer(Io& io, ClearFaultsResponse& p) { Fields(io, p.remaining_latched); }
template <typename Io> constexpr void Transfer(Io& io, AcquireLeaseRequest& p) {
    Fields(io, p.requested_timeout_ms, p.client_nonce);
}
template <typename Io> constexpr void Transfer(Io& io, AcquireLeaseResponse& p) {
    Fields(io, p.lease_id, p.granted_timeout_ms, p.client_nonce);
}
template <typename Io> constexpr void Transfer(Io& io, LeasePayload& p) { Fields(io, p.lease_id); }
template <typename Io> constexpr void Transfer(Io& io, KeepaliveResponse& p) {
    Fields(io, p.lease_id, p.remaining_timeout_ms);
}
template <typename Io> constexpr void Transfer(Io& io, MoveResponse& p) { Fields(io, p.accepted_motion_source); }
template <typename Io> constexpr void Transfer(Io& io, StopRequest& p) { Fields(io, p.lease_id, p.reason_code); }
template <typename Io> constexpr void Transfer(Io& io, StopResponse& p) { Fields(io, p.stop_state); }
template <typename Io> constexpr void Transfer(Io& io, MoveToRequest& p) { Fields(io, p.lease_id, p.target_position); }
template <typename Io> constexpr void Transfer(Io& io, MoveToResponse& p) { Fields(io, p.accepted_target_position); }
template <typename Io> constexpr void Transfer(Io& io, PositionInfo& p) {
    Fields(io, p.current_position, p.target_position, p.position_valid, p.moving);
}
template <typename Io> constexpr void Transfer(Io& io, CalibrateRequest& p) { Fields(io, p.lease_id, p.mode); }
template <typename Io> constexpr void Transfer(Io& io, CalibrateResponse& p) { Fields(io, p.calibration_state); }
template <typename Io> constexpr void Transfer(Io& io, MemoryList& p) {
    Fields(io, p.slot_count, p.valid_bitmap);
    io.Reserved(2);
}
template <typename Io> constexpr void Transfer(Io& io, MemorySlotRequest& p) { Fields(io, p.slot_index); }
template <typename Io> constexpr void Transfer(Io& io, MemoryReadResponse& p) {
    Fields(io, p.slot_index, p.valid);
    io.Reserved(2);
    Fields(io, p.stored_position);
}
template <typename Io> constexpr void Transfer(Io& io, MemoryWriteRequest& p) {
    Fields(io, p.slot_index, p.mode);
    io.Reserved(2);
    Fields(io, p.stored_position);
}
template <typename Io> constexpr void Transfer(Io& io, MemoryValidResponse& p) { Fields(io, p.slot_index, p.valid); }
template <typename Io> constexpr void Transfer(Io& io, MemoryRecallRequest& p) {
    Fields(io, p.lease_id, p.slot_index);
}
template <typename Io> constexpr void Transfer(Io& io, MemoryRecallResponse& p) {
    Fields(io, p.slot_index, p.accepted_target_position);
}

template <typename T> constexpr size_t TransferSize() {
    Counter counter;
    T value{};
    Transfer(counter, value);
    return counter.Size();
}

}  // namespace

// Bitwise instead of table-driven: a frame has at most 62 bytes, and the table would cost 512 bytes.
uint16_t Crc16(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000u) != 0 ? (crc << 1) ^ 0x1021u : crc << 1;
        }
        crc &= 0xFFFFu;
    }
    return static_cast<uint16_t>(crc);
}

size_t EncodeFrame(const Frame& frame, uint8_t (&out)[kTransactionSize]) {
    // Cleared before the length check: a caller that misses the error sends "no frame", not the old one.
    std::fill_n(out, kTransactionSize, uint8_t{0});
    if (frame.len > kMaxPayloadSize) return 0;

    out[kOffSof] = kSof;
    out[kOffVersion] = kVersion;
    out[kOffType] = static_cast<uint8_t>(frame.type);
    out[kOffFlags] = frame.flags;
    out[kOffSeq] = frame.seq;
    out[kOffCode] = frame.code;
    out[kOffArg] = frame.arg;
    out[kOffLen] = frame.len;
    std::copy_n(frame.payload, frame.len, out + kHeaderSize);

    const size_t crc_offset = kHeaderSize + frame.len;
    const uint16_t crc = Crc16(out, crc_offset);
    out[crc_offset] = Byte(crc, 0);
    out[crc_offset + 1] = Byte(crc, 1);
    return crc_offset + kCrcSize;
}

DecodeResult DecodeFrame(const uint8_t* data, size_t size, Frame& out) {
    if (size == 0 || data[kOffSof] != kSof) return DecodeResult::kNoFrame;
    if (size < kHeaderSize) return DecodeResult::kBadLength;
    // Before everything else: another version may use another layout.
    if (data[kOffVersion] != kVersion) return DecodeResult::kBadVersion;
    if (!IsKnownType(data[kOffType])) return DecodeResult::kBadType;

    const uint8_t len = data[kOffLen];
    if (len > kMaxPayloadSize) return DecodeResult::kBadLength;
    const size_t crc_offset = kHeaderSize + len;
    if (size < crc_offset + kCrcSize) return DecodeResult::kBadLength;

    const uint16_t crc = Crc16(data, crc_offset);
    if (data[crc_offset] != Byte(crc, 0) || data[crc_offset + 1] != Byte(crc, 1)) return DecodeResult::kBadCrc;

    const uint8_t* const padding = data + crc_offset + kCrcSize;
    if (std::any_of(padding, data + size, [](uint8_t b) { return b != 0; })) return DecodeResult::kBadPadding;

    out = Frame{};  // no bytes of an earlier frame behind the payload
    out.type = static_cast<FrameType>(data[kOffType]);
    out.flags = data[kOffFlags];
    out.seq = data[kOffSeq];
    out.code = data[kOffCode];
    out.arg = data[kOffArg];
    out.len = len;
    std::copy_n(data + kHeaderSize, len, out.payload);
    return DecodeResult::kOk;
}

template <typename T> void Put(Frame& frame, const T& value) {
    // Also the proof that Writer and Reader stay inside Frame::payload.
    static_assert(TransferSize<T>() == kWireSize<T> && kWireSize<T> <= kMaxPayloadSize);
    T copy = value;
    Writer writer(frame.payload);
    Transfer(writer, copy);
    frame.len = kWireSize<T>;
}

template <typename T> bool Get(const Frame& frame, T& out) {
    static_assert(TransferSize<T>() == kWireSize<T> && kWireSize<T> <= kMaxPayloadSize);
    if (frame.len != kWireSize<T>) return false;
    Reader reader(frame.payload);
    Transfer(reader, out);
    return true;
}

// A payload type that is missing here fails at link time in the code that uses it.
// NOLINTBEGIN(bugprone-macro-parentheses): a type in a declaration cannot be parenthesised.
#define BEKANTX_INSTANTIATE(T)              \
    template void Put<T>(Frame&, const T&); \
    template bool Get<T>(const Frame&, T&)
// NOLINTEND(bugprone-macro-parentheses)

BEKANTX_INSTANTIATE(EventPayload);
BEKANTX_INSTANTIATE(PingPayload);
BEKANTX_INSTANTIATE(ProtocolInfo);
BEKANTX_INSTANTIATE(StatusSummary);
BEKANTX_INSTANTIATE(ExtendedStatus);
BEKANTX_INSTANTIATE(FaultInfo);
BEKANTX_INSTANTIATE(ClearFaultsRequest);
BEKANTX_INSTANTIATE(ClearFaultsResponse);
BEKANTX_INSTANTIATE(AcquireLeaseRequest);
BEKANTX_INSTANTIATE(AcquireLeaseResponse);
BEKANTX_INSTANTIATE(LeasePayload);
BEKANTX_INSTANTIATE(KeepaliveResponse);
BEKANTX_INSTANTIATE(MoveResponse);
BEKANTX_INSTANTIATE(StopRequest);
BEKANTX_INSTANTIATE(StopResponse);
BEKANTX_INSTANTIATE(MoveToRequest);
BEKANTX_INSTANTIATE(MoveToResponse);
BEKANTX_INSTANTIATE(PositionInfo);
BEKANTX_INSTANTIATE(CalibrateRequest);
BEKANTX_INSTANTIATE(CalibrateResponse);
BEKANTX_INSTANTIATE(MemoryList);
BEKANTX_INSTANTIATE(MemorySlotRequest);
BEKANTX_INSTANTIATE(MemoryReadResponse);
BEKANTX_INSTANTIATE(MemoryWriteRequest);
BEKANTX_INSTANTIATE(MemoryValidResponse);
BEKANTX_INSTANTIATE(MemoryRecallRequest);
BEKANTX_INSTANTIATE(MemoryRecallResponse);

#undef BEKANTX_INSTANTIATE

}  // namespace bekantx::link
