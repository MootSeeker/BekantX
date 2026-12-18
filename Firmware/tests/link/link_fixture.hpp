// Fakes around the link server and a simple SPI master.
#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <deque>
#include <iterator>
#include <optional>
#include <vector>

#include "bekantx/link_codec.hpp"
#include "link/link_server.hpp"

namespace link_test {

using namespace bekantx;
using namespace bekantx::link;

using Bytes = std::array<uint8_t, kTransactionSize>;

class FakeClock final : public port::IClock {
public:
    uint32_t NowMs() const override { return now; }
    uint32_t now = 1000;
};

// Records every call. An accepted motion runs until Stop(); the hold is recorded, not enforced.
class FakeDesk final : public desk::IDeskController {
public:
    enum class Kind { kUp, kDown, kMoveTo, kCalibrate, kRefresh, kStop, kClearFaults };
    struct Call {
        Kind kind;
        desk::Source source = desk::Source::kNone;
        int32_t position = 0;
        uint32_t hold_ms = 0;
        desk::StopReason reason = desk::StopReason::kUser;
        uint16_t mask = 0;
    };

    desk::Result MoveUp(desk::Source s, uint32_t hold) override {
        return Motion({Kind::kUp, s, 0, hold}, desk::MotionState::kMovingUp);
    }
    desk::Result MoveDown(desk::Source s, uint32_t hold) override {
        return Motion({Kind::kDown, s, 0, hold}, desk::MotionState::kMovingDown);
    }
    desk::Result MoveTo(desk::Source s, int32_t position, uint32_t hold) override {
        return Motion({Kind::kMoveTo, s, position, hold}, desk::MotionState::kMovingUp);
    }
    desk::Result StartCalibration(desk::Source s, uint32_t hold) override {
        snapshot.calibration = desk::CalibrationState::kRunning;
        return Motion({Kind::kCalibrate, s, 0, hold}, desk::MotionState::kCalibrating);
    }
    void RefreshHold(desk::Source s, uint32_t hold) override { calls.push_back({Kind::kRefresh, s, 0, hold}); }
    bool Stop(desk::Source s, desk::StopReason reason) override {
        calls.push_back({Kind::kStop, s, 0, 0, reason});
        const bool was_moving = Moving();
        snapshot.motion = desk::MotionState::kIdle;
        snapshot.motion_source = desk::Source::kNone;
        return was_moving;
    }
    void SetLocalOverride(bool active) override { snapshot.local_override = active; }
    uint16_t ClearFaults(uint16_t mask) override {
        calls.push_back({Kind::kClearFaults, desk::Source::kNone, 0, 0, desk::StopReason::kUser, mask});
        snapshot.latched_faults = static_cast<uint16_t>(snapshot.latched_faults & ~mask);
        return snapshot.latched_faults;
    }
    void ReportFault(uint16_t) override {}
    desk::Snapshot GetSnapshot() const override { return snapshot; }
    bool PopEvent(desk::DeskEvent& out) override {
        if (events.empty()) return false;
        out = events.front();
        events.pop_front();
        return true;
    }

    bool Moving() const { return snapshot.motion != desk::MotionState::kIdle; }
    void StartLocalMotion() {
        snapshot.motion = desk::MotionState::kMovingDown;
        snapshot.motion_source = desk::Source::kLocal;
    }
    size_t Count(Kind kind) const {
        return static_cast<size_t>(
            std::count_if(calls.begin(), calls.end(), [&](const Call& c) { return c.kind == kind; }));
    }
    size_t Motions() const {
        return Count(Kind::kUp) + Count(Kind::kDown) + Count(Kind::kMoveTo) + Count(Kind::kCalibrate);
    }

    desk::Snapshot snapshot;
    desk::Result result = desk::Result::kAccepted;
    std::vector<Call> calls;
    std::deque<desk::DeskEvent> events;

private:
    desk::Result Motion(const Call& call, desk::MotionState motion) {
        calls.push_back(call);
        if (result == desk::Result::kAccepted) {
            snapshot.motion = motion;
            snapshot.motion_source = call.source;
        }
        return result;
    }
};

class FakeMemory final : public desk::IMemorySlots {
public:
    uint8_t SlotCount() const override { return 4; }
    bool Read(uint8_t slot, int32_t& position) const override {
        if (slot >= 4 || !slots[slot]) return false;
        position = *slots[slot];
        return true;
    }
    bool Write(uint8_t slot, int32_t position) override {
        if (slot >= 4) return false;
        ++changes;
        slots[slot] = position;
        return true;
    }
    bool Delete(uint8_t slot) override {
        if (slot >= 4) return false;
        ++changes;
        slots[slot].reset();
        return true;
    }
    std::array<std::optional<int32_t>, 4> slots;
    int changes = 0;
};

inline Bytes Encode(const Frame& frame) {
    uint8_t wire[kTransactionSize];
    EncodeFrame(frame, wire);
    Bytes out;
    std::copy(std::begin(wire), std::end(wire), out.begin());
    return out;
}

inline Frame RequestFrame(Opcode op, uint8_t seq) {
    Frame f;
    f.type = FrameType::kRequest;
    f.seq = seq;
    f.code = static_cast<uint8_t>(op);
    return f;
}
template <typename T> Frame RequestFrame(Opcode op, uint8_t seq, const T& payload) {
    Frame f = RequestFrame(op, seq);
    Put(f, payload);
    return f;
}
// Any of the five commands that need a lease.
inline Frame MotionFrame(Opcode op, uint8_t seq, uint16_t lease) {
    switch (op) {
        case Opcode::kMoveToPosition: return RequestFrame(op, seq, MoveToRequest{lease, 2000});
        case Opcode::kCalibrateStart: return RequestFrame(op, seq, CalibrateRequest{lease, 0});
        case Opcode::kMemoryRecall: return RequestFrame(op, seq, MemoryRecallRequest{lease, 1});
        default: return RequestFrame(op, seq, LeasePayload{lease});
    }
}
inline Frame PollFrame() {
    Frame f;
    f.type = FrameType::kPoll;
    return f;
}

struct Link {
    struct Event {
        EventCode code;
        uint16_t fault_code;
    };

    Link() {
        desk.snapshot.system = desk::SystemState::kReady;
        desk.snapshot.position_valid = true;
        desk.snapshot.position = 1000;
        desk.snapshot.target = 1000;
        desk.snapshot.upper_limit = 6500;
    }

    // One chip-select period; returns what the master receives in it.
    Frame Transfer(const Bytes& mosi, bool complete = true) {
        uint8_t miso[kTransactionSize];
        server.PrepareTx(miso);
        server.OnTransaction(mosi.data(), complete);
        Frame received;
        REQUIRE(DecodeFrame(miso, sizeof miso, received) == DecodeResult::kOk);
        return received;
    }
    Frame Poll() { return Transfer(Encode(PollFrame())); }

    // Sends and polls until the response arrives. Events on the way are kept.
    Frame Exchange(const Frame& request) {
        Note(Transfer(Encode(request)));
        for (int i = 0; i < 20; ++i) {
            const Frame f = Poll();
            if (f.type == FrameType::kResponse && f.seq == request.seq && f.arg == request.code) {
                if (f.code >= 0x10) CHECK(f.len == 0);  // section 5.3
                return f;
            }
            Note(f);
        }
        FAIL("no response");
        return {};
    }
    uint8_t NextSeq() {
        if (++seq == 0) ++seq;
        return seq;
    }
    Frame Request(Opcode op) { return Exchange(RequestFrame(op, NextSeq())); }
    template <typename T> Frame Request(Opcode op, const T& payload) {
        return Exchange(RequestFrame(op, NextSeq(), payload));
    }
    Frame Motion(Opcode op, uint16_t lease) { return Exchange(MotionFrame(op, NextSeq(), lease)); }
    uint16_t Acquire(uint16_t timeout_ms = 500) {
        const Frame f = Request(Opcode::kAcquireLease, AcquireLeaseRequest{timeout_ms, 0xCAFE});
        AcquireLeaseResponse r{};
        REQUIRE(f.code == static_cast<uint8_t>(Status::kOk));
        REQUIRE(Get(f, r));
        return r.lease_id;
    }
    void Advance(uint32_t ms) {
        for (uint32_t i = 0; i < ms; ++i) {
            ++clock.now;
            server.Tick();
        }
    }
    void Drain() {
        for (int i = 0; i < 20; ++i) Note(Poll());
    }
    void Note(const Frame& f) {
        if (f.type != FrameType::kEvent) return;
        EventPayload p{};
        REQUIRE(Get(f, p));
        CHECK(f.seq == 0);
        CHECK(f.arg == 0);
        events.push_back({static_cast<EventCode>(f.code), p.fault_code});
    }
    size_t EventCount(EventCode code) const {
        return static_cast<size_t>(
            std::count_if(events.begin(), events.end(), [&](const Event& e) { return e.code == code; }));
    }
    uint16_t TransportErrors() {
        ExtendedStatus s{};
        REQUIRE(Get(Request(Opcode::kGetExtendedStatus), s));
        return s.transport_error_count;
    }

    FakeClock clock;
    FakeDesk desk;
    FakeMemory memory;
    LinkServer server{desk, memory, clock};
    uint8_t seq = 0;
    std::vector<Event> events;
};

inline bool Is(const Frame& f, Status status) {
    return f.type == FrameType::kResponse && f.code == static_cast<uint8_t>(status);
}

template <typename T> T Payload(const Frame& f) {
    T out{};
    REQUIRE(Get(f, out));
    return out;
}

inline constexpr Opcode kMotionOpcodes[] = {Opcode::kMoveUp, Opcode::kMoveDown, Opcode::kMoveToPosition,
                                            Opcode::kCalibrateStart, Opcode::kMemoryRecall};

}  // namespace link_test
