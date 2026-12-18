// Frames, queues, lease and duplicates as described in Docs/inter-controller-protocol.md.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "link_fixture.hpp"

using namespace link_test;
using Kind = FakeDesk::Kind;

namespace {

struct Length {
    Opcode op;
    int len;
};
// Written from section 11, not taken from kWireSize.
constexpr Length kRequestLengths[] = {
    {Opcode::kPing, 4},          {Opcode::kGetProtocolInfo, 0}, {Opcode::kGetStatusSummary, 0},
    {Opcode::kGetExtendedStatus, 0}, {Opcode::kGetFaults, 0},   {Opcode::kClearFaults, 2},
    {Opcode::kAcquireLease, 6},  {Opcode::kKeepalive, 2},       {Opcode::kReleaseLease, 2},
    {Opcode::kMoveUp, 2},        {Opcode::kMoveDown, 2},        {Opcode::kStop, 3},
    {Opcode::kMoveToPosition, 6}, {Opcode::kGetPosition, 0},    {Opcode::kCalibrateStart, 3},
    {Opcode::kMemoryList, 0},    {Opcode::kMemoryRead, 1},      {Opcode::kMemoryWrite, 8},
    {Opcode::kMemoryDelete, 1},  {Opcode::kMemoryRecall, 3},
};
static_assert(std::size(kRequestLengths) == 20);  // all commands of section 11

}  // namespace

// --- Validation --------------------------------------------------------------------------------

TEST_CASE("every command checks its exact length before it acts") {
    for (const Length& c : kRequestLengths) {
        CAPTURE(static_cast<int>(c.op));
        Link link;
        const uint16_t lease = link.Acquire();
        for (int len = 0; len <= static_cast<int>(kMaxPayloadSize); ++len) {
            if (len == c.len) continue;
            CAPTURE(len);
            Frame f = RequestFrame(c.op, link.NextSeq());
            f.len = static_cast<uint8_t>(len);
            f.payload[0] = static_cast<uint8_t>(lease & 0xFF);  // the valid lease where there is one
            f.payload[1] = static_cast<uint8_t>(lease >> 8);
            CHECK(Is(link.Exchange(f), Status::kInvalidLength));
        }
        CHECK(link.desk.calls.empty());
        CHECK(link.memory.changes == 0);
        // The lease is still the same one, so none of the lease commands acted either.
        CHECK(Is(link.Motion(Opcode::kMoveUp, lease), Status::kAccepted));
        // And with the right length the command is known.
        Frame good = RequestFrame(c.op, link.NextSeq());
        good.len = static_cast<uint8_t>(c.len);
        const Frame r = link.Exchange(good);
        CHECK_FALSE(Is(r, Status::kInvalidLength));
        CHECK_FALSE(Is(r, Status::kInvalidOpcode));
    }
}

TEST_CASE("undefined opcodes are refused without side effects") {
    Link link;
    const uint16_t lease = link.Acquire(1000);
    int undefined = 0;
    for (int op = 1; op <= 255; ++op) {
        if (std::any_of(std::begin(kRequestLengths), std::end(kRequestLengths),
                        [op](const Length& c) { return static_cast<int>(c.op) == op; })) {
            continue;
        }
        ++undefined;
        CHECK(Is(link.Motion(static_cast<Opcode>(op), lease), Status::kInvalidOpcode));
    }
    CHECK(undefined == 235);
    CHECK(Is(link.Request(Opcode::kPoll), Status::kProtocolError));  // a poll is not a request
    CHECK(link.desk.calls.empty());
    CHECK(link.memory.changes == 0);
}

TEST_CASE("invalid frames have no effect on desk and memory and are counted") {
    Link link;
    link.memory.slots[1] = 3000;
    const uint16_t lease = link.Acquire(1000);
    std::vector<Bytes> bad;
    for (const Opcode op : {Opcode::kMoveUp, Opcode::kMoveDown, Opcode::kMoveToPosition, Opcode::kCalibrateStart,
                            Opcode::kMemoryRecall, Opcode::kMemoryDelete, Opcode::kStop, Opcode::kClearFaults}) {
        Frame f = MotionFrame(op, 200, lease);
        if (op == Opcode::kMemoryDelete) f = RequestFrame(op, 200, MemorySlotRequest{1});
        if (op == Opcode::kStop) f = RequestFrame(op, 200, StopRequest{lease, 0});
        const Bytes good = Encode(f);
        const size_t end = kHeaderSize + f.len + kCrcSize;
        const auto with = [&](size_t offset, uint8_t value) {
            Bytes b = good;
            b[offset] = value;
            bad.push_back(b);
        };
        with(0, 0x00);                                        // no start of frame
        with(1, 0x02);                                        // version
        with(2, 0x12);                                        // type
        with(7, 55);                                          // length
        with(end - 1, static_cast<uint8_t>(~good[end - 1]));  // CRC
        with(end, 0x01);                                      // padding
        with(63, 0x80);
        for (const FrameType type : {FrameType::kPoll, FrameType::kResponse, FrameType::kEvent, FrameType::kIdle}) {
            Frame wrong = f;  // intact, but not a request
            wrong.type = type;
            bad.push_back(Encode(wrong));
        }
    }
    const uint16_t errors = link.TransportErrors();
    for (const Bytes& b : bad) CHECK(link.Transfer(b).type != FrameType::kResponse);
    CHECK(link.desk.calls.empty());
    CHECK(link.memory.changes == 0);
    CHECK(bad.size() == 88);
    CHECK(link.TransportErrors() - errors == 88);
    link.Drain();
    CHECK(link.EventCount(EventCode::kTransportError) > 0);
    // Undamaged, the same commands work.
    CHECK(Is(link.Motion(Opcode::kMoveUp, lease), Status::kAccepted));
}

TEST_CASE("sequence number 0 is a protocol error") {
    Link link;
    const uint16_t lease = link.Acquire();
    for (const Opcode op : kMotionOpcodes) {
        CHECK(Is(link.Exchange(MotionFrame(op, 0, lease)), Status::kProtocolError));
    }
    CHECK(link.desk.calls.empty());
}

// --- Transactions and queues -------------------------------------------------------------------

TEST_CASE("an incomplete transaction changes nothing but the error counter") {
    Link link;
    const uint16_t lease = link.Acquire();
    const uint16_t errors = link.TransportErrors();

    // A command in an incomplete transaction is not executed, even if its bytes look complete.
    (void)link.Transfer(Encode(MotionFrame(Opcode::kMoveUp, 100, lease)), false);
    CHECK(link.desk.calls.empty());
    link.server.OnTransaction(nullptr, false);

    // A response that did not get through is offered again, unchanged.
    (void)link.Transfer(Encode(RequestFrame(Opcode::kPing, 101, PingPayload{0x12345678})));
    for (int i = 0; i < 3; ++i) CHECK(link.Transfer(Encode(PollFrame()), false).seq == 101);
    CHECK(Payload<PingPayload>(link.Poll()).nonce == 0x12345678);
    CHECK(link.Poll().type == FrameType::kIdle);

    CHECK(link.TransportErrors() - errors == 5);
    link.Drain();
    CHECK(link.events.empty());
}

TEST_CASE("an idle frame is sent when nothing is waiting") {
    Link link;
    const Frame f = link.Poll();
    CHECK(f.type == FrameType::kIdle);
    CHECK(f.code == static_cast<uint8_t>(Status::kIdle));
    CHECK(f.seq == 0);
    CHECK(f.arg == 0);
    CHECK(f.len == 0);
}

TEST_CASE("events cannot push out a response or a stop") {
    Link link;
    const uint16_t lease = link.Acquire();
    REQUIRE(Is(link.Motion(Opcode::kMoveUp, lease), Status::kAccepted));
    const auto flood = [&link] {
        for (uint16_t i = 0; i < 100; ++i) link.desk.events.push_back({desk::DeskEventType::kFaultRaised, i});
        link.server.Tick();
    };
    flood();
    (void)link.Transfer(Encode(RequestFrame(Opcode::kStop, 99, StopRequest{0, 0})));
    flood();
    CHECK(link.desk.Count(Kind::kStop) == 1);
    const Frame f = link.Poll();
    CHECK(Is(f, Status::kOk));
    CHECK(f.seq == 99);
    // The newest events are kept, in order.
    link.events.clear();
    link.Drain();
    REQUIRE(link.events.size() == LinkServer::kEventQueueSize);
    for (size_t i = 0; i < link.events.size(); ++i) CHECK(link.events[i].fault_code == 100 - link.events.size() + i);
}

TEST_CASE("an event that is dropped while it is on the wire does not take another one with it") {
    Link link;
    const auto raise = [&link](uint16_t fault) {
        link.desk.events.push_back({desk::DeskEventType::kFaultRaised, fault});
        link.server.Tick();
    };
    for (uint16_t i = 0; i < LinkServer::kEventQueueSize; ++i) raise(i);
    uint8_t tx[kTransactionSize];
    link.server.PrepareTx(tx);  // event 0
    raise(100);                 // drops event 0 from the queue
    const Bytes poll = Encode(PollFrame());
    link.server.OnTransaction(poll.data(), true);
    link.Drain();
    REQUIRE(link.events.size() == LinkServer::kEventQueueSize);
    CHECK(link.events.front().fault_code == 1);
    CHECK(link.events.back().fault_code == 100);
}

TEST_CASE("requests whose answers nobody fetches: bounded, and stop still works") {
    Link link;
    link.desk.StartLocalMotion();
    // The target would have to forget PrepareTx() for this to happen.
    for (int i = 0; i < 1000; ++i) {
        const Bytes b = Encode(RequestFrame(Opcode::kPing, link.NextSeq(), PingPayload{1}));
        link.server.OnTransaction(b.data(), true);
    }
    const Bytes stop = Encode(RequestFrame(Opcode::kStop, link.NextSeq(), StopRequest{0, 0}));
    link.server.OnTransaction(stop.data(), true);
    CHECK(link.desk.Count(Kind::kStop) == 1);
    Frame last;
    for (size_t i = 0; i < LinkServer::kResponseQueueSize; ++i) last = link.Poll();
    CHECK(last.arg == static_cast<uint8_t>(Opcode::kStop));
    CHECK(link.Poll().type == FrameType::kIdle);
}

TEST_CASE("a disturbed line does not hide the important events") {
    Link link;
    link.desk.events.push_back({desk::DeskEventType::kObstruction, 1});
    link.server.Tick();
    Bytes noise{};
    noise.fill(0x55);
    for (int i = 0; i < 50; ++i) link.server.OnTransaction(noise.data(), true);
    link.Drain();
    CHECK(link.EventCount(EventCode::kCollisionDetected) == 1);
    CHECK(link.EventCount(EventCode::kTransportError) == 1);
}

// --- Lease -------------------------------------------------------------------------------------

TEST_CASE("the granted timeout stays within the limits") {
    struct Case {
        uint16_t requested, granted;
    };
    for (const Case c : {Case{0, 100}, Case{99, 100}, Case{100, 100}, Case{500, 500}, Case{1000, 1000},
                         Case{1001, 1000}, Case{0xFFFF, 1000}}) {
        CAPTURE(c.requested);
        Link link;
        const auto r = Payload<AcquireLeaseResponse>(
            link.Request(Opcode::kAcquireLease, AcquireLeaseRequest{c.requested, 0xA1B2C3D4}));
        CHECK(r.granted_timeout_ms == c.granted);
        CHECK(r.client_nonce == 0xA1B2C3D4);
        CHECK(r.lease_id != 0);
        // One millisecond before the end it still works, then no longer.
        link.Advance(c.granted - 1u);
        CHECK(Is(link.Motion(Opcode::kMoveUp, r.lease_id), Status::kAccepted));
        CHECK(link.desk.calls.back().hold_ms == 1);
        link.Advance(1);
        CHECK(Is(link.Motion(Opcode::kMoveUp, r.lease_id), Status::kLeaseExpired));
    }
}

TEST_CASE("lease IDs are never 0 and not reused immediately") {
    Link link;
    uint16_t previous = 0;
    bool repeated = false;
    for (int i = 0; i < 66000; ++i) {
        const uint16_t id = link.Acquire();
        if (id == 0 || id == previous) repeated = true;
        previous = id;
    }
    CHECK_FALSE(repeated);
}

TEST_CASE("motion needs a valid lease, stop never does") {
    for (const Opcode op : kMotionOpcodes) {
        CAPTURE(static_cast<int>(op));
        Link link;
        link.memory.slots[1] = 3000;
        const auto refused = [&](uint16_t id, Status status) {
            const size_t motions = link.desk.Motions();
            CHECK(Is(link.Motion(op, id), status));
            CHECK(link.desk.Motions() == motions);
            const size_t stops = link.desk.Count(Kind::kStop);
            CHECK(Is(link.Request(Opcode::kStop, StopRequest{id, 0}), Status::kOk));
            CHECK(link.desk.Count(Kind::kStop) == stops + 1);
        };
        refused(0, Status::kLeaseRequired);
        refused(1, Status::kLeaseRequired);

        const uint16_t first = link.Acquire();
        refused(0, Status::kLeaseRequired);
        refused(static_cast<uint16_t>(first + 1), Status::kAccessDenied);
        CHECK(Is(link.Motion(op, first), Status::kAccepted));
        link.Advance(500);
        refused(first, Status::kLeaseExpired);

        const uint16_t second = link.Acquire();
        refused(first, Status::kAccessDenied);
        const uint16_t third = link.Acquire();  // replaces the second one
        refused(second, Status::kAccessDenied);
        CHECK(Is(link.Request(Opcode::kReleaseLease, LeasePayload{third}), Status::kOk));
        refused(third, Status::kLeaseExpired);
        // Neither keepalive nor release bring it back.
        CHECK(Is(link.Request(Opcode::kKeepalive, LeasePayload{third}), Status::kLeaseExpired));
        CHECK(Is(link.Request(Opcode::kReleaseLease, LeasePayload{third}), Status::kLeaseExpired));
        refused(third, Status::kLeaseExpired);
    }
}

TEST_CASE("only a keepalive with the right ID extends the lease and the hold") {
    Link link;
    const uint16_t lease = link.Acquire(500);
    link.Advance(200);
    REQUIRE(Is(link.Motion(Opcode::kMoveToPosition, lease), Status::kAccepted));
    CHECK(link.desk.calls.back().hold_ms == 300);  // the rest of the lease, not a new one

    link.Advance(200);
    const auto k = Payload<KeepaliveResponse>(link.Request(Opcode::kKeepalive, LeasePayload{lease}));
    CHECK(k.lease_id == lease);
    CHECK(k.remaining_timeout_ms == 500);
    REQUIRE(link.desk.Count(Kind::kRefresh) == 1);
    CHECK(link.desk.calls.back().hold_ms == 500);
    CHECK(link.desk.calls.back().source == desk::Source::kRemote);

    link.Advance(499);
    const auto wrong = static_cast<uint16_t>(lease + 1);
    CHECK(Is(link.Request(Opcode::kKeepalive, LeasePayload{wrong}), Status::kAccessDenied));
    CHECK(Is(link.Request(Opcode::kPing, PingPayload{1}), Status::kOk));
    CHECK(Is(link.Request(Opcode::kGetPosition), Status::kOk));
    CHECK(link.desk.Moving());
    CHECK(link.desk.Count(Kind::kRefresh) == 1);
    link.Advance(1);
    CHECK_FALSE(link.desk.Moving());
}

TEST_CASE("an expired lease stops the remote motion and is reported, also across the clock wrap") {
    for (const uint32_t start : {1000u, UINT32_MAX - 499u, UINT32_MAX - 250u, UINT32_MAX, 0u}) {
        CAPTURE(start);
        Link link;
        link.clock.now = start;
        const uint16_t lease = link.Acquire(500);
        REQUIRE(Is(link.Motion(Opcode::kMoveUp, lease), Status::kAccepted));
        link.Advance(499);
        CHECK(link.desk.Moving());
        CHECK(link.desk.Count(Kind::kStop) == 0);
        link.Advance(1);
        CHECK_FALSE(link.desk.Moving());
        REQUIRE(link.desk.Count(Kind::kStop) == 1);
        CHECK(link.desk.calls.back().reason == desk::StopReason::kLinkLost);
        link.Advance(3000);
        link.Drain();
        CHECK(link.EventCount(EventCode::kLeaseExpired) == 1);
        CHECK(link.desk.Count(Kind::kStop) == 1);
    }
}

TEST_CASE("a late command is refused although Tick() has not run yet") {
    for (const Opcode op : {Opcode::kMoveUp, Opcode::kKeepalive}) {
        CAPTURE(static_cast<int>(op));
        Link link;
        const uint16_t lease = link.Acquire(500);
        REQUIRE(Is(link.Motion(Opcode::kMoveDown, lease), Status::kAccepted));
        link.clock.now += 500;
        CHECK(Is(link.Motion(op, lease), Status::kLeaseExpired));
        CHECK_FALSE(link.desk.Moving());
        CHECK(link.desk.Motions() == 1);
        CHECK(link.desk.Count(Kind::kRefresh) == 0);
    }
}

TEST_CASE("release and replacement stop the remote motion") {
    for (const bool release : {true, false}) {
        CAPTURE(release);
        Link link;
        const uint16_t lease = link.Acquire();
        REQUIRE(Is(link.Motion(Opcode::kMoveUp, lease), Status::kAccepted));
        if (release) {
            const Frame r = link.Request(Opcode::kReleaseLease, LeasePayload{lease});
            CHECK(Payload<LeasePayload>(r).lease_id == lease);
        } else {
            CHECK(link.Acquire() != lease);
        }
        CHECK_FALSE(link.desk.Moving());
        CHECK(link.desk.Count(Kind::kStop) == 1);
        link.Drain();
        CHECK(link.EventCount(EventCode::kLeaseExpired) == 0);
    }
}

TEST_CASE("a local motion does not care about the lease") {
    for (int how = 0; how < 3; ++how) {
        CAPTURE(how);
        Link link;
        const uint16_t lease = link.Acquire();
        REQUIRE(Is(link.Motion(Opcode::kMoveUp, lease), Status::kAccepted));
        link.desk.StartLocalMotion();  // the user takes over
        if (how == 0) link.Advance(500);
        if (how == 1) (void)link.Request(Opcode::kReleaseLease, LeasePayload{lease});
        if (how == 2) (void)link.Acquire();
        CHECK(link.desk.Moving());
        CHECK(link.desk.Count(Kind::kStop) == 0);
    }
}

// --- Duplicates --------------------------------------------------------------------------------

TEST_CASE("a motion command sent twice is executed once and answered twice") {
    for (const Opcode op : kMotionOpcodes) {
        CAPTURE(static_cast<int>(op));
        Link link;
        link.memory.slots[1] = 3000;
        const uint16_t lease = link.Acquire();
        const Frame f = MotionFrame(op, 0x44, lease);
        const Frame first = link.Exchange(f);
        CHECK(Is(first, Status::kAccepted));
        // Rubbish and polls in between do not make it a new command.
        (void)link.Transfer(Bytes{});
        (void)link.Transfer(Encode(f), false);
        const Frame second = link.Exchange(f);
        CHECK(Encode(second) == Encode(first));
        CHECK(link.desk.Motions() == 1);
    }
}

TEST_CASE("the same sequence number with other content is a new request") {
    Link link;
    const uint16_t lease = link.Acquire();
    (void)link.Exchange(RequestFrame(Opcode::kMoveToPosition, 0x44, MoveToRequest{lease, 2000}));
    (void)link.Exchange(RequestFrame(Opcode::kMoveToPosition, 0x44, MoveToRequest{lease, 2001}));
    CHECK(link.desk.Motions() == 2);
    (void)link.Exchange(RequestFrame(Opcode::kMoveUp, 0x44, LeasePayload{lease}));
    (void)link.Exchange(RequestFrame(Opcode::kMoveDown, 0x44, LeasePayload{lease}));
    CHECK(link.desk.Motions() == 4);
    (void)link.Exchange(RequestFrame(Opcode::kMoveDown, 0x45, LeasePayload{lease}));
    CHECK(link.desk.Motions() == 5);
}

TEST_CASE("other repeated commands are not executed twice either") {
    Link link;
    const Frame store = RequestFrame(Opcode::kMemoryWrite, 0x10, MemoryWriteRequest{0, 0, 0});
    CHECK(Is(link.Exchange(store), Status::kOk));
    link.desk.snapshot.position = 1500;
    CHECK(Is(link.Exchange(store), Status::kOk));
    CHECK(link.memory.slots[0] == 1000);

    const Frame acquire = RequestFrame(Opcode::kAcquireLease, 0x11, AcquireLeaseRequest{500, 1});
    const auto a = Payload<AcquireLeaseResponse>(link.Exchange(acquire));
    const auto b = Payload<AcquireLeaseResponse>(link.Exchange(acquire));
    CHECK(a.lease_id == b.lease_id);
    CHECK(Is(link.Motion(Opcode::kMoveUp, a.lease_id), Status::kAccepted));
}

TEST_CASE("a repeated stop stops again, with the answer of the first one") {
    // A secondary that restarts may send exactly the same bytes while a new motion is running.
    Link link;
    link.desk.StartLocalMotion();
    const Frame stop = RequestFrame(Opcode::kStop, 1, StopRequest{0, 0});
    const Frame first = link.Exchange(stop);
    CHECK(Payload<StopResponse>(first).stop_state == 1);
    CHECK(Encode(link.Exchange(stop)) == Encode(first));
    link.desk.StartLocalMotion();
    CHECK(Encode(link.Exchange(stop)) == Encode(first));
    CHECK_FALSE(link.desk.Moving());
}
