#include <doctest/doctest.h>

#include <vector>

#include "rig.hpp"

using namespace bekantx;
using namespace bekantx::lin;
using test::Rig;

namespace {

// Runs up to the moment the heartbeat of a new cycle was sent. Older records are dropped.
void AlignToCycle(Rig& rig) {
    rig.desk.ClearRecords();
    REQUIRE(sim::RunUntil(rig.clock, 300, [&] { rig.master.Tick(); }, [&] {
        return !rig.desk.Frames().empty() && rig.desk.Frames().back().id == kNodeHeartbeat;
    }));
}

// Delivers a perfect answer of the left motor together with a bus error, which is what a framing
// error on the last byte can look like. (The simulated desk stays silent on a damaged frame.)
class NoisyPort final : public port::ILinPort {
public:
    explicit NoisyPort(sim::SimulatedDesk& desk) : desk_(desk) {}
    bool Send(const uint8_t* data, size_t len) override {
        error_ = noisy && data[0] == ProtectedId(kNodeMotorLeft);
        return desk_.Send(data, len);
    }
    size_t Receive(uint8_t* out, size_t max) override { return desk_.Receive(out, max); }
    bool TakeBusError() override {
        const bool error = error_;
        error_ = false;
        return desk_.TakeBusError() || error;
    }
    bool noisy = false;

private:
    sim::SimulatedDesk& desk_;
    bool error_ = false;
};

}  // namespace

TEST_CASE("one cycle polls the nodes in the documented order and slots") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.desk.SetPosition(Side::kLeft, 1800);
    AlignToCycle(rig);
    const uint32_t start = rig.clock.NowMs();
    rig.desk.ClearRecords();
    rig.Run(100);  // up to and including the next heartbeat

    const std::vector<uint8_t> ids = {8, 9, 16, 16, 16, 16, 16, 16, 1, 18, 17};
    const std::vector<uint32_t> times = {5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 100};
    const auto& frames = rig.desk.Frames();
    REQUIRE(frames.size() == ids.size());
    for (size_t i = 0; i < ids.size(); ++i) {
        CAPTURE(i);
        CHECK(frames[i].id == ids[i]);
        CHECK(frames[i].time_ms - start == times[i]);
    }
    CHECK(frames[9].data == std::vector<uint8_t>{1800 & 0xFF, 1800 >> 8, 0xFC});  // idle at the lower motor
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("slot length and slots per cycle come from the configuration") {
    desk::DeskConfig config;
    config.lin_slot_ms = 8;
    config.lin_slots_per_cycle = 15;
    uint32_t cycle_ms = 120;
    SUBCASE("as configured") {}
    SUBCASE("too short values are raised to what the bus needs") {
        config.lin_slot_ms = 0;
        config.lin_slots_per_cycle = 3;
        cycle_ms = 4 * 12;
    }
    Rig rig(0, {}, config);
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.desk.ClearRecords();
    rig.Run(5 * cycle_ms);
    const auto& commands = rig.desk.Commands();
    REQUIRE(commands.size() == 5);
    CHECK(commands[4].time_ms - commands[0].time_ms == 4 * cycle_ms);
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("motor data arrives decoded and before the command slot of the same cycle") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.desk.SetPosition(Side::kLeft, 0x1234);
    rig.desk.SetPosition(Side::kRight, 0x0567);
    AlignToCycle(rig);
    rig.desk.ClearRecords();
    REQUIRE(rig.NextMotorData());
    const MotorStatus& left = rig.master.Motor(Side::kLeft);
    CHECK(left.position == 0x1234);
    CHECK(left.state == MotorState::kIdle);
    CHECK(left.valid);
    CHECK(left.missed == 0);
    CHECK(rig.master.Motor(Side::kRight).position == 0x0567);
    CHECK(rig.desk.Commands().empty());  // still time to react in this cycle
}

TEST_CASE("the command frame carries whatever is set when its slot begins") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    REQUIRE(rig.master.SetCommand(MotorCommand::kAnnounce, 2000));
    rig.Run(100);
    REQUIRE(rig.master.SetCommand(MotorCommand::kUp, 2000));
    rig.Run(300);
    CHECK(rig.desk.Commands().back().command == MotorCommand::kUp);
    AlignToCycle(rig);
    rig.Run(49);  // one millisecond before the command slot
    rig.desk.ClearRecords();
    REQUIRE(rig.master.SetCommand(MotorCommand::kStop, 2100));
    rig.Run(1);
    REQUIRE(rig.desk.Commands().size() == 1);
    CHECK(rig.desk.Commands()[0].command == MotorCommand::kStop);
    CHECK(rig.desk.Commands()[0].position == 2100);
}

TEST_CASE("a sent command is confirmed only after the frame left without an error") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    AlignToCycle(rig);
    const uint32_t count = rig.master.LastSent().count;
    REQUIRE(rig.master.SetCommand(MotorCommand::kStop, 77));
    rig.Run(49);
    CHECK(rig.master.LastSent().count == count);
    SUBCASE("clean") {
        rig.Run(6);
        CHECK(rig.master.LastSent().count == count + 1);
        CHECK(rig.master.LastSent().command == MotorCommand::kStop);
        CHECK(rig.master.LastSent().position == 77);
    }
    SUBCASE("damaged on the bus, confirmed one cycle later") {
        rig.desk.Bus().damaged_frames = 1;
        rig.Run(6);
        CHECK(rig.master.LastSent().count == count);
        CHECK(rig.master.BusErrors() == 1);
        rig.Run(100);
        CHECK(rig.master.LastSent().count == count + 1);
    }
}

TEST_CASE("missing or damaged answers invalidate only the motor concerned") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    REQUIRE(rig.NextMotorData());
    const uint16_t position = rig.master.Motor(Side::kLeft).position;

    SUBCASE("no answer") { rig.desk.Faults(Side::kLeft).no_answer = true; }
    SUBCASE("wrong checksum") { rig.desk.Faults(Side::kLeft).corrupt_checksum = true; }
    rig.desk.SetPosition(Side::kLeft, 4000);
    for (uint8_t i = 1; i <= 5; ++i) {
        REQUIRE(rig.NextMotorData());
        const MotorStatus& left = rig.master.Motor(Side::kLeft);
        CHECK_FALSE(left.valid);
        CHECK(left.missed == i);
        CHECK(left.position == position);  // last trusted value
        CHECK(rig.master.Motor(Side::kRight).valid);
        CHECK(rig.master.Motor(Side::kRight).missed == 0);
    }
    rig.Run(30000);
    CHECK(rig.master.Motor(Side::kLeft).missed == 255);  // saturates, never looks healthy again

    rig.desk.Faults(Side::kLeft) = {};
    REQUIRE(rig.NextMotorData());
    CHECK(rig.master.Motor(Side::kLeft).valid);
    CHECK(rig.master.Motor(Side::kLeft).missed == 0);
    CHECK(rig.master.Motor(Side::kLeft).position == 4000);
}

TEST_CASE("no answer from both motors") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.desk.Faults(Side::kLeft).no_answer = true;
    rig.desk.Faults(Side::kRight).no_answer = true;
    rig.Run(350);
    CHECK(rig.master.Motor(Side::kLeft).missed >= 3);
    CHECK(rig.master.Motor(Side::kRight).missed >= 3);
    CHECK(rig.desk.Commands().back().command == MotorCommand::kIdle);
}

TEST_CASE("an unknown state byte is reported as unknown, not as idle") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    CHECK(rig.master.Motor(Side::kRight).state == MotorState::kIdle);
    rig.desk.Faults(Side::kRight).raw_state = 0x7B;
    REQUIRE(rig.NextMotorData());
    CHECK(rig.master.Motor(Side::kRight).valid);
    CHECK(rig.master.Motor(Side::kRight).raw_state == 0x7B);
    CHECK(rig.master.Motor(Side::kRight).state == MotorState::kUnknown);
    CHECK(MotorStatus{}.state == MotorState::kUnknown);
}

TEST_CASE("a bus error on the motor answer invalidates it even if the bytes look right") {
    sim::FakeClock clock;
    sim::SimulatedDesk desk(clock);
    NoisyPort port(desk);
    LinMaster master(port, clock, desk::DeskConfig{});
    const auto tick = [&] { master.Tick(); };
    REQUIRE(sim::RunUntil(clock, 3000, tick, [&] { return master.CurrentPhase() == Phase::kRunning; }));
    port.noisy = true;
    sim::RunFor(clock, 200, tick);
    CHECK_FALSE(master.Motor(Side::kLeft).valid);
    CHECK(master.Motor(Side::kLeft).missed == 2);
    CHECK(master.Motor(Side::kRight).valid);
    CHECK(master.BusErrors() == 2);
}

TEST_CASE("a dead bus is counted and does not stop the schedule") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.desk.Bus().dead = true;
    const uint32_t cycles = rig.master.CompletedCycles();
    rig.Run(1000);
    CHECK(rig.master.CompletedCycles() - cycles == 10);
    CHECK(rig.master.Motor(Side::kLeft).missed >= 9);
    CHECK(rig.master.BusErrors() >= 100);
}

TEST_CASE("a port that refuses frames stops the cycle counter, so the watchdog can act") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.Run(200);
    rig.desk.Bus().port_refuses = true;
    const uint32_t cycles = rig.master.CompletedCycles();
    rig.Run(1000);
    CHECK(rig.master.CompletedCycles() == cycles);
    CHECK(rig.master.RefusedFrames() > 50);
    CHECK_FALSE(rig.master.Motor(Side::kLeft).valid);
    CHECK_FALSE(rig.master.Motor(Side::kRight).valid);
    CHECK(rig.master.Motor(Side::kLeft).missed >= 5);
    rig.desk.Bus().port_refuses = false;
    rig.Run(200);
    CHECK(rig.master.CompletedCycles() > cycles);
    CHECK(rig.master.Motor(Side::kLeft).valid);
}

TEST_CASE("a frame refused for a moment is sent late, with the newest command") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    AlignToCycle(rig);
    REQUIRE(rig.master.SetCommand(MotorCommand::kUp, 2000));
    rig.Run(49);
    rig.desk.ClearRecords();
    rig.desk.Bus().port_refuses = true;
    rig.Run(2);
    CHECK(rig.desk.Commands().empty());
    REQUIRE(rig.master.SetCommand(MotorCommand::kStop, 2000));
    rig.desk.Bus().port_refuses = false;
    rig.Run(1);
    REQUIRE(rig.desk.Commands().size() == 1);
    CHECK(rig.desk.Commands()[0].command == MotorCommand::kStop);
}

TEST_CASE("the clock may wrap at any point") {
    // Startup takes about 0.9 s: the wrap falls into startup, retry wait and runtime.
    for (const uint32_t before_wrap : {1U, 400U, 903U, 1500U, 2345U}) {
        CAPTURE(before_wrap);
        Rig reference;
        Rig rig(0U - before_wrap);
        const bool fail_first = before_wrap == 1500U;
        for (Rig* r : {&reference, &rig}) {
            r->desk.Faults(Side::kLeft).absent = fail_first;
            r->Run(1200);
            r->desk.Faults(Side::kLeft).absent = false;
            r->Run(4000);
        }
        CHECK(rig.clock.NowMs() == 5200 - before_wrap);  // it did wrap
        CHECK(rig.master.StartupFailures() == (fail_first ? 1 : 0));
        CHECK(rig.master.CurrentPhase() == Phase::kRunning);
        // Exactly the behaviour of a run without a wrap.
        REQUIRE(rig.desk.Frames().size() == reference.desk.Frames().size());
        uint32_t different = 0;
        for (size_t i = 0; i < rig.desk.Frames().size(); ++i) {
            const auto& a = rig.desk.Frames()[i];
            const auto& b = reference.desk.Frames()[i];
            different += a.time_ms + before_wrap != b.time_ms || a.id != b.id || a.data != b.data ? 1U : 0U;
        }
        CHECK(different == 0);
        CHECK(rig.desk.Violations() == 0);
    }
}

TEST_CASE("late ticks skip no command frame and never send two frames in one slot") {
    for (const uint32_t delay : {3U, 7U, 23U, 100U, 1000U}) {
        for (uint32_t offset = 0; offset < 100; offset += 3) {  // hits every slot of the cycle
            CAPTURE(delay);
            CAPTURE(offset);
            Rig rig;
            REQUIRE(rig.RunToPhase(Phase::kRunning));
            AlignToCycle(rig);
            rig.Run(offset);
            rig.clock.Advance(delay);
            rig.master.Tick();
            rig.master.Tick();  // a second call at the same instant must not send again
            rig.Run(400);

            const auto& frames = rig.desk.Frames();
            uint32_t too_close = 0;
            uint32_t complete_cycles = 0;
            uint32_t wrong_cycles = 0;
            int commands = -1;  // -1: before the first heartbeat
            for (size_t i = 0; i < frames.size(); ++i) {
                if (i > 0 && frames[i].time_ms - frames[i - 1].time_ms < rig.config.lin_slot_ms) {
                    ++too_close;
                }
                if (frames[i].id == kNodeHeartbeat) {
                    complete_cycles += commands >= 0 ? 1U : 0U;
                    wrong_cycles += commands >= 0 && commands != 1 ? 1U : 0U;
                    commands = 0;
                } else if (frames[i].id == kNodeCommand && commands >= 0) {
                    ++commands;
                }
            }
            CHECK(too_close == 0);
            CHECK(wrong_cycles == 0);
            CHECK(complete_cycles >= 3);
            CHECK(rig.desk.Violations() == 0);
        }
    }
}
