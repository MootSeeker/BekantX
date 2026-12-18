// The simulator is the only witness for later packages, so its own behaviour needs proof too.
#include <doctest/doctest.h>

#include <cstdlib>

#include "rig.hpp"

using namespace bekantx;
using namespace bekantx::lin;
using test::Rig;

namespace {

int32_t Reported(const Rig& rig, Side side) { return rig.master.Motor(side).position; }

void StartMotion(Rig& rig, MotorCommand command, uint16_t position = 0) {
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    REQUIRE(rig.master.SetCommand(MotorCommand::kAnnounce, 2000));
    rig.Run(100);
    REQUIRE(rig.master.SetCommand(command, position));
}

}  // namespace

TEST_CASE("sim: up, stop with overrun, down") {
    Rig rig;
    StartMotion(rig, MotorCommand::kUp);
    rig.Run(1500);
    CHECK(rig.desk.Moving());
    CHECK(rig.master.Motor(Side::kLeft).state == MotorState::kMoving);
    CHECK(rig.desk.Position(Side::kLeft) > 2400);
    REQUIRE(rig.master.SetCommand(MotorCommand::kStop, 2000));
    const size_t sent = rig.desk.Commands().size();
    REQUIRE(sim::RunUntil(rig.clock, 110, [&] { rig.master.Tick(); },
                          [&] { return rig.desk.Commands().size() > sent; }));
    const int32_t at_stop = rig.desk.Position(Side::kLeft);
    rig.Run(1000);
    CHECK_FALSE(rig.desk.Moving());
    // v^2 / 2a = 380^2 / 3000 = 48 steps
    CHECK(rig.desk.Position(Side::kLeft) - at_stop >= 46);
    CHECK(rig.desk.Position(Side::kLeft) - at_stop <= 50);
    CHECK(rig.master.Motor(Side::kLeft).state == MotorState::kIdle);
    CHECK(Reported(rig, Side::kLeft) == rig.desk.Position(Side::kLeft));

    const int32_t top = rig.desk.Position(Side::kLeft);
    StartMotion(rig, MotorCommand::kDown);
    rig.Run(1000);
    CHECK(rig.desk.Position(Side::kLeft) < top - 200);
    CHECK(rig.desk.Violations() == 0);
    CHECK_FALSE(rig.desk.HitEndStop());
}

TEST_CASE("sim: slow motion ends at the target from both sides") {
    for (const uint16_t target : {uint16_t{1900}, uint16_t{2100}}) {
        CAPTURE(target);
        Rig rig;
        StartMotion(rig, MotorCommand::kSlow, target);
        rig.Run(300);
        CHECK(rig.master.Motor(Side::kRight).state == MotorState::kMovingSlow);
        rig.Run(1000);
        CHECK(rig.desk.Position(Side::kLeft) == target);
        CHECK(rig.desk.Position(Side::kRight) == target);
        CHECK_FALSE(rig.desk.Moving());
    }
}

TEST_CASE("sim: motion needs the announcement") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    REQUIRE(rig.master.SetCommand(MotorCommand::kUp, 2000));
    rig.Run(500);
    CHECK(rig.desk.Position(Side::kLeft) == 2000);
    CHECK(rig.desk.UnannouncedMotions() > 0);
}

TEST_CASE("sim: end stop is noticed") {
    Rig rig;
    rig.desk.SetPosition(Side::kLeft, 6500);
    StartMotion(rig, MotorCommand::kUp);
    rig.Run(1500);
    CHECK(rig.desk.Position(Side::kLeft) == 6600);
    CHECK(rig.desk.HitEndStop());
}

TEST_CASE("sim: motor faults") {
    Rig rig;
    StartMotion(rig, MotorCommand::kUp);
    rig.Run(500);
    sim::MotorFaults& left = rig.desk.Faults(Side::kLeft);
    const int32_t at_fault = rig.desk.Position(Side::kLeft);
    SUBCASE("blocked") {
        left.blocked = true;
        rig.Run(400);
        CHECK(rig.master.Motor(Side::kLeft).state == MotorState::kBlocked);
        CHECK(rig.desk.Position(Side::kLeft) == at_fault);
        CHECK(rig.desk.Position(Side::kRight) > at_fault + 100);
    }
    SUBCASE("error") {
        left.error = true;
        rig.Run(400);
        CHECK(rig.master.Motor(Side::kLeft).state == MotorState::kError);
        CHECK(rig.desk.Position(Side::kLeft) == at_fault);
    }
    SUBCASE("stuck without saying so") {
        left.stuck = true;
        rig.Run(400);
        CHECK(rig.master.Motor(Side::kLeft).state == MotorState::kMoving);
        CHECK(rig.desk.Position(Side::kLeft) == at_fault);
    }
    SUBCASE("drift") {
        left.speed_percent = 50;
        rig.Run(1000);
        const int32_t drift = rig.desk.Position(Side::kRight) - rig.desk.Position(Side::kLeft);
        CHECK(drift > 150);
        CHECK(drift < 210);
    }
}

TEST_CASE("sim: what happens without command frames is a switch") {
    sim::SimConfig sc;
    SUBCASE("stops") { sc.on_command_loss = sim::CommandLoss::kStopsAfterCycles; }
    SUBCASE("keeps moving") { sc.on_command_loss = sim::CommandLoss::kKeepsMoving; }
    Rig rig(0, sc);
    StartMotion(rig, MotorCommand::kUp);
    rig.Run(500);
    rig.clock.Advance(200);  // two frames missing: still moving in both cases
    CHECK(rig.desk.Moving());
    rig.clock.Advance(800);
    CHECK(rig.desk.Moving() == (sc.on_command_loss == sim::CommandLoss::kKeepsMoving));
}

TEST_CASE("sim: calibration restores a lost position") {
    Rig rig;
    rig.desk.LosePosition(Side::kRight, 50);
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    CHECK(Reported(rig, Side::kRight) == 50);
    CHECK_FALSE(rig.desk.Calibrated(Side::kRight));
    StartMotion(rig, MotorCommand::kCalibrate);
    rig.Run(500);
    CHECK(rig.master.Motor(Side::kRight).state == MotorState::kCalibrating);
    const auto both_done = [&] {
        return rig.master.Motor(Side::kLeft).state == MotorState::kCalibrated &&
               rig.master.Motor(Side::kRight).state == MotorState::kCalibrated;
    };
    REQUIRE(sim::RunUntil(rig.clock, 20000, [&] { rig.master.Tick(); }, both_done));
    CHECK_FALSE(rig.desk.Calibrated(Side::kRight));  // not before the end command
    REQUIRE(rig.master.SetCommand(MotorCommand::kCalibrateEnd, 0));
    rig.Run(200);
    CHECK(rig.desk.Calibrated(Side::kRight));
    CHECK(rig.master.Motor(Side::kRight).state == MotorState::kIdle);
    CHECK(std::abs(Reported(rig, Side::kRight) - 162) <= 1);
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("sim: power cycle forgets the discovery") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.desk.PowerCycle();
    rig.Run(300);
    CHECK_FALSE(rig.master.Motor(Side::kLeft).valid);
    rig.master.Restart();
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    CHECK(rig.master.Motor(Side::kLeft).valid);
}

TEST_CASE("sim: wrong frames are noticed") {
    sim::FakeClock clock;
    sim::SimulatedDesk desk(clock);
    const uint8_t data[] = {0, 0, 0};
    Frame frame = BuildWrite(kNodeHeartbeat, data, 3);
    frame.bytes[4] ^= 0x10;
    CHECK(desk.Send(frame.bytes.data(), frame.size));
    CHECK(desk.BadFrames() == 1);
    clock.Advance(10);
    const uint8_t bad_pid = 0x09;  // node 9 without parity
    CHECK(desk.Send(&bad_pid, 1));
    CHECK(desk.BadFrames() == 2);
    clock.Advance(10);
    const Frame read = BuildRead(kNodeAux1);
    CHECK(desk.Send(read.bytes.data(), read.size));
    CHECK(desk.Send(read.bytes.data(), read.size));  // without a pause
    CHECK(desk.Collisions() == 1);
    CHECK(desk.TakeBusError());
    CHECK_FALSE(desk.TakeBusError());
}
