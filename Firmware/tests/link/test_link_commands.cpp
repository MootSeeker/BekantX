// What each command hands to the desk and the memory, and what it answers.
#include "link_fixture.hpp"

using namespace link_test;
using Kind = FakeDesk::Kind;

TEST_CASE("stop passes on its reason and reports whether something moved") {
    struct Case {
        uint8_t code;
        desk::StopReason reason;
    };
    for (const Case c : {Case{0, desk::StopReason::kUser}, Case{1, desk::StopReason::kNetworkLost},
                         Case{2, desk::StopReason::kLinkLost}, Case{3, desk::StopReason::kOther},
                         Case{4, desk::StopReason::kOther}, Case{255, desk::StopReason::kOther}}) {
        CAPTURE(static_cast<int>(c.code));
        Link link;
        CHECK(Payload<StopResponse>(link.Request(Opcode::kStop, StopRequest{0, c.code})).stop_state == 0);
        link.desk.StartLocalMotion();
        CHECK(Payload<StopResponse>(link.Request(Opcode::kStop, StopRequest{77, c.code})).stop_state == 1);
        CHECK(link.desk.calls.back().reason == c.reason);
        CHECK(link.desk.calls.back().source == desk::Source::kRemote);
    }
}

TEST_CASE("stop works in every state of the desk") {
    for (int system = 0; system <= 5; ++system) {
        CAPTURE(system);
        Link link;
        link.desk.snapshot = {};
        link.desk.snapshot.system = static_cast<desk::SystemState>(system);
        link.desk.snapshot.active_faults = 0xFF;
        link.desk.snapshot.local_override = true;
        CHECK(Is(link.Request(Opcode::kStop, StopRequest{0, 0}), Status::kOk));
        CHECK(link.desk.Count(Kind::kStop) == 1);
    }
}

TEST_CASE("desk results become the documented status codes") {
    struct Case {
        desk::Result result;
        Status status;
    };
    const Case cases[] = {{desk::Result::kAccepted, Status::kAccepted},
                          {desk::Result::kAlreadyThere, Status::kOk},
                          {desk::Result::kNotReady, Status::kInvalidState},
                          {desk::Result::kRestricted, Status::kCalibrationRequired},
                          {desk::Result::kFaultActive, Status::kFaultActive},
                          {desk::Result::kOutOfRange, Status::kRangeError},
                          {desk::Result::kAtLimit, Status::kRangeError},
                          {desk::Result::kLocalOverride, Status::kSafetyRejected}};
    for (const Case& c : cases) {
        for (const Opcode op : kMotionOpcodes) {
            CAPTURE(static_cast<int>(op));
            CAPTURE(static_cast<int>(c.status));
            Link link;
            link.memory.slots[1] = 3000;
            const uint16_t lease = link.Acquire();
            link.desk.result = c.result;
            CHECK(Is(link.Motion(op, lease), c.status));
            CHECK(link.desk.Motions() == 1);
        }
    }
}

TEST_CASE("accepted motion commands reach the desk and are answered with their payload") {
    Link link;
    link.memory.slots[2] = 3210;
    const uint16_t lease = link.Acquire();
    CHECK(Payload<MoveResponse>(link.Motion(Opcode::kMoveUp, lease)).accepted_motion_source == 2);
    CHECK(link.desk.calls.back().kind == Kind::kUp);
    CHECK(Payload<MoveResponse>(link.Motion(Opcode::kMoveDown, lease)).accepted_motion_source == 2);
    CHECK(link.desk.calls.back().kind == Kind::kDown);

    const Frame to = link.Request(Opcode::kMoveToPosition, MoveToRequest{lease, -7});
    CHECK(Payload<MoveToResponse>(to).accepted_target_position == -7);
    CHECK(link.desk.calls.back().kind == Kind::kMoveTo);
    CHECK(link.desk.calls.back().position == -7);  // the range is the desk's decision

    const Frame recall = link.Request(Opcode::kMemoryRecall, MemoryRecallRequest{lease, 2});
    CHECK(Payload<MemoryRecallResponse>(recall).slot_index == 2);
    CHECK(Payload<MemoryRecallResponse>(recall).accepted_target_position == 3210);
    CHECK(link.desk.calls.back().kind == Kind::kMoveTo);
    CHECK(link.desk.calls.back().position == 3210);

    const Frame calibrate = link.Request(Opcode::kCalibrateStart, CalibrateRequest{lease, 0});
    CHECK(Payload<CalibrateResponse>(calibrate).calibration_state == 2);
    CHECK(link.desk.calls.back().kind == Kind::kCalibrate);

    CHECK(link.desk.calls.size() == 5);
    for (const FakeDesk::Call& call : link.desk.calls) CHECK(call.source == desk::Source::kRemote);
}

TEST_CASE("motion commands with a bad argument do not reach the desk") {
    Link link;
    const uint16_t lease = link.Acquire();
    CHECK(Is(link.Request(Opcode::kCalibrateStart, CalibrateRequest{lease, 1}), Status::kRangeError));
    CHECK(Is(link.Request(Opcode::kCalibrateStart, CalibrateRequest{lease, 255}), Status::kRangeError));
    CHECK(Is(link.Request(Opcode::kMemoryRecall, MemoryRecallRequest{lease, 1}), Status::kNotFound));  // empty
    CHECK(Is(link.Request(Opcode::kMemoryRecall, MemoryRecallRequest{lease, 4}), Status::kNotFound));
    CHECK(link.desk.calls.empty());
}

TEST_CASE("memory positions can be listed, read and deleted") {
    Link link;
    link.memory.slots[1] = 3000;
    const auto list = Payload<MemoryList>(link.Request(Opcode::kMemoryList));
    CHECK(list.slot_count == 4);
    CHECK(list.valid_bitmap == 0x02);

    const auto used = Payload<MemoryReadResponse>(link.Request(Opcode::kMemoryRead, MemorySlotRequest{1}));
    CHECK(used.slot_index == 1);
    CHECK(used.valid == 1);
    CHECK(used.stored_position == 3000);
    const auto empty = Payload<MemoryReadResponse>(link.Request(Opcode::kMemoryRead, MemorySlotRequest{3}));
    CHECK(empty.slot_index == 3);
    CHECK(empty.valid == 0);
    CHECK(empty.stored_position == 0);
    CHECK(Is(link.Request(Opcode::kMemoryRead, MemorySlotRequest{4}), Status::kNotFound));

    const auto removed = Payload<MemoryValidResponse>(link.Request(Opcode::kMemoryDelete, MemorySlotRequest{1}));
    CHECK(removed.slot_index == 1);
    CHECK(removed.valid == 0);
    CHECK_FALSE(link.memory.slots[1].has_value());
    CHECK(Is(link.Request(Opcode::kMemoryDelete, MemorySlotRequest{4}), Status::kNotFound));
}

TEST_CASE("memory positions are only written when they make sense") {
    Link link;
    const auto write = [&link](uint8_t slot, uint8_t mode, int32_t position) {
        return link.Request(Opcode::kMemoryWrite, MemoryWriteRequest{slot, mode, position});
    };
    const auto stored = Payload<MemoryValidResponse>(write(3, 0, 9999));
    CHECK(stored.slot_index == 3);
    CHECK(stored.valid == 1);
    CHECK(link.memory.slots[3] == 1000);  // the current position, not the field
    CHECK(Is(write(0, 1, 0), Status::kOk));
    CHECK(link.memory.slots[0] == 0);
    CHECK(Is(write(0, 1, 6500), Status::kOk));
    CHECK(link.memory.slots[0] == 6500);

    const int changes = link.memory.changes;
    CHECK(Is(write(0, 1, 6501), Status::kRangeError));
    CHECK(Is(write(0, 1, -1), Status::kRangeError));
    CHECK(Is(write(0, 1, INT32_MIN), Status::kRangeError));
    CHECK(Is(write(0, 2, 100), Status::kRangeError));
    CHECK(Is(write(4, 1, 100), Status::kNotFound));
    CHECK(Is(write(255, 0, 100), Status::kNotFound));
    link.desk.StartLocalMotion();
    CHECK(Is(write(0, 0, 0), Status::kInvalidState));
    (void)link.desk.Stop(desk::Source::kLocal, desk::StopReason::kUser);
    link.desk.snapshot.position_valid = false;
    CHECK(Is(write(0, 0, 0), Status::kCalibrationRequired));
    CHECK(Is(write(0, 1, 100), Status::kCalibrationRequired));
    CHECK(link.memory.changes == changes);
}

TEST_CASE("a position stored slightly outside the limits can be recalled") {
    Link link;
    link.desk.snapshot.position = -3;
    CHECK(Is(link.Request(Opcode::kMemoryWrite, MemoryWriteRequest{0, 0, 0}), Status::kOk));
    CHECK(link.memory.slots[0] == 0);
    link.desk.snapshot.position = 6504;
    CHECK(Is(link.Request(Opcode::kMemoryWrite, MemoryWriteRequest{0, 0, 0}), Status::kOk));
    CHECK(link.memory.slots[0] == 6500);
}

TEST_CASE("status queries return the snapshot of the desk") {
    Link link;
    CHECK(Payload<PingPayload>(link.Request(Opcode::kPing, PingPayload{0xFFFFFFFF})).nonce == 0xFFFFFFFF);
    const auto info = Payload<ProtocolInfo>(link.Request(Opcode::kGetProtocolInfo));
    CHECK(info.major == 1);
    CHECK(info.minor == 0);
    CHECK(info.max_frame_size == 64);
    CHECK(info.caps0 == 0x07);
    CHECK(info.caps1 == 0);

    desk::Snapshot& s = link.desk.snapshot;
    s.system = desk::SystemState::kRestricted;
    s.motion = desk::MotionState::kMovingDown;
    s.motion_source = desk::Source::kRemote;
    s.calibration = desk::CalibrationState::kFailed;
    s.limit_flags = desk::kLimitLower;
    s.active_faults = 0x0102;
    s.latched_faults = 0x0304;
    s.last_fault = 7;
    s.position = -5;
    s.target = 1234;
    s.upper_limit = 6501;
    s.lower_limit_height = 6200;

    const auto p = Payload<StatusSummary>(link.Request(Opcode::kGetStatusSummary));
    CHECK(p.system_state == 3);
    CHECK(p.motion_state == 2);
    CHECK(p.calibration_state == 3);
    CHECK(p.limit_flags == 2);
    CHECK(p.fault_flags == 0x0102);
    CHECK(p.event_counter == 0);
    CHECK(p.current_position == -5);
    CHECK(p.target_position == 1234);

    auto e = Payload<ExtendedStatus>(link.Request(Opcode::kGetExtendedStatus));
    CHECK(e.lower_limit == 0);
    CHECK(e.upper_limit == 6501);
    CHECK(e.supply_mv == 0xFFFF);
    CHECK(e.transport_error_count == 0);
    CHECK(e.last_fault_code == 7);
    CHECK(e.lower_limit_height == 6200);
    CHECK(e.status_flags == 0b01101);  // remote motion, position valid, restricted
    (void)link.Acquire();
    s.system = desk::SystemState::kReady;
    s.position_valid = false;
    s.local_override = true;
    s.motion_source = desk::Source::kLocal;
    e = Payload<ExtendedStatus>(link.Request(Opcode::kGetExtendedStatus));
    CHECK(e.status_flags == 0b10010);  // local override, lease

    const auto pos = Payload<PositionInfo>(link.Request(Opcode::kGetPosition));
    CHECK(pos.current_position == -5);
    CHECK(pos.target_position == 1234);
    CHECK(pos.position_valid == 0);
    CHECK(pos.moving == 1);

    link.desk.events.push_back({desk::DeskEventType::kFaultCleared, 0});
    link.server.Tick();
    const auto f = Payload<FaultInfo>(link.Request(Opcode::kGetFaults));
    CHECK(f.active == 0x0102);
    CHECK(f.latched == 0x0304);
    CHECK(f.last_fault_code == 7);
    CHECK(f.last_event_code == 0x21);
    const Frame cleared = link.Request(Opcode::kClearFaults, ClearFaultsRequest{0x0300});
    CHECK(Payload<ClearFaultsResponse>(cleared).remaining_latched == 0x0004);
    CHECK(link.desk.calls.back().mask == 0x0300);
    CHECK(Payload<StatusSummary>(link.Request(Opcode::kGetStatusSummary)).event_counter == 1);
}

TEST_CASE("desk events arrive as link events") {
    struct Case {
        desk::DeskEventType type;
        uint8_t code;
    };
    const Case cases[] = {{desk::DeskEventType::kFaultRaised, 0x20},   {desk::DeskEventType::kFaultCleared, 0x21},
                          {desk::DeskEventType::kObstruction, 0x22},   {desk::DeskEventType::kMotionComplete, 0x23},
                          {desk::DeskEventType::kMotionAborted, 0x24}, {desk::DeskEventType::kStateChanged, 0x27}};
    Link link;
    uint16_t fault = 1;
    for (const Case& c : cases) link.desk.events.push_back({c.type, fault++});
    link.server.Tick();
    link.Drain();
    REQUIRE(link.events.size() == std::size(cases));
    for (size_t i = 0; i < std::size(cases); ++i) {
        CHECK(static_cast<uint8_t>(link.events[i].code) == cases[i].code);
        CHECK(link.events[i].fault_code == i + 1);
    }
}
