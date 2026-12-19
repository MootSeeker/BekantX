// Obstruction, motor error, drift and fault bookkeeping of DeskController against the simulated desk.
#include <doctest/doctest.h>

#include <vector>

#include "rig.hpp"

using namespace bekantx;
using namespace bekantx::desk;
using lin::MotorCommand;
using lin::Side;
using test::DeskRig;

namespace {

constexpr uint32_t kHold = 300;

void StartMoving(DeskRig& rig, bool up, Source source = Source::kLocal) {
    REQUIRE(rig.Ready());
    REQUIRE((up ? rig.ctl.MoveUp(source, kHold) : rig.ctl.MoveDown(source, kHold)) == Result::kAccepted);
    sim::RunUntil(rig.clock, 1500, [&] { rig.ctl.Tick(); rig.ctl.RefreshHold(source, kHold); },
                  [&] { return rig.sim.Moving(); });
    REQUIRE(rig.sim.Moving());
}

Result Request(DeskRig& rig, bool up, Source source) {
    return up ? rig.ctl.MoveUp(source, kHold) : rig.ctl.MoveDown(source, kHold);
}

std::vector<DeskEvent> Drain(DeskRig& rig) {
    std::vector<DeskEvent> out;
    DeskEvent e;
    while (rig.ctl.PopEvent(e)) {
        out.push_back(e);
    }
    return out;
}

bool Has(const std::vector<DeskEvent>& events, DeskEventType type, uint16_t code) {
    for (const DeskEvent& e : events) {
        if (e.type == type && e.fault_code == code) {
            return true;
        }
    }
    return false;
}

bool Active(DeskRig& rig, uint16_t bit) { return (rig.ctl.GetSnapshot().active_faults & bit) != 0; }

// Drives into a blocked motor, keeps the key pressed until the desk stands, then removes the cause.
void HitObstruction(DeskRig& rig, bool up) {
    StartMoving(rig, up);
    rig.sim.Faults(Side::kRight).blocked = true;
    rig.RunHeld(Source::kLocal, 600);
    rig.sim.Faults(Side::kRight).blocked = false;
    rig.RunHeld(Source::kLocal, 600);  // the key stays pressed: nothing may resume
    REQUIRE(rig.Idle());
    REQUIRE_FALSE(rig.sim.Moving());
    REQUIRE(Active(rig, kFaultObstruction));
}

}  // namespace

TEST_CASE("faults: a blocked motor stops the desk at once, up and down, without reversal") {
    for (const bool up : {true, false}) {
        CAPTURE(up);
        DeskRig rig;
        StartMoving(rig, up);
        Drain(rig);
        const size_t before = rig.sim.Commands().size();
        rig.sim.Faults(Side::kLeft).blocked = true;
        rig.RunHeld(Source::kLocal, 300);
        CHECK(rig.Motion() != (up ? MotionState::kMovingUp : MotionState::kMovingDown));
        const Snapshot s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == kFaultObstruction);
        CHECK(s.latched_faults == kFaultObstruction);
        CHECK(s.last_fault == 1);
        CHECK(s.system == SystemState::kReady);  // not a blocking fault
        CHECK(Has(Drain(rig), DeskEventType::kObstruction, 1));
        rig.RunHeld(Source::kLocal, 1500);       // key still refreshed
        CHECK_FALSE(rig.sim.Moving());
        for (size_t i = before; i < rig.sim.Commands().size(); ++i) {
            const MotorCommand c = rig.sim.Commands()[i].command;
            CHECK(c != (up ? MotorCommand::kDown : MotorCommand::kUp));
        }
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("faults: one frozen motor that still claims to move is an obstruction") {
    for (const bool up : {true, false}) {
        for (const Side side : {Side::kLeft, Side::kRight}) {
            CAPTURE(up);
            CAPTURE(static_cast<int>(side));
            // With the default limits a frozen motor shows as drift first (15 mm after 0.4 s, the
            // progress check needs 1.4 s), so drift is switched off to test the progress check alone.
            DeskConfig config;
            config.max_drift_raw = 100000;
            DeskRig rig(0, {}, config);
            StartMoving(rig, up);
            rig.sim.Faults(side).stuck = true;  // the other motor keeps moving
            rig.RunHeld(Source::kLocal, 2500);
            CHECK(Active(rig, kFaultObstruction));
            CHECK(rig.Motion() == MotionState::kIdle);
            CHECK_FALSE(rig.sim.Moving());
            CHECK(Request(rig, up, Source::kLocal) == Result::kFaultActive);
            CHECK(rig.sim.Violations() == 0);
        }
    }
}

TEST_CASE("faults: after an obstruction one direction is refused, the other is free") {
    SUBCASE("refused for every source, the opposite direction frees both after real movement") {
        DeskRig rig;
        HitObstruction(rig, true);
        CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
        CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kFaultActive);
        CHECK(rig.ctl.MoveDown(Source::kRemote, kHold) == Result::kFaultActive);  // remote waits
        REQUIRE(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);
        rig.RunHeld(Source::kLocal, 600);
        CHECK(rig.sim.Moving());
        CHECK_FALSE(Active(rig, kFaultObstruction));  // acknowledged by real movement
        CHECK(rig.ctl.GetSnapshot().latched_faults == kFaultObstruction);
        rig.Run(kHold + 200);
        REQUIRE(rig.Idle());
        CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);
        REQUIRE(rig.ctl.Stop(Source::kLocal, StopReason::kUser));
        REQUIRE(rig.Idle());
        CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kAccepted);
        CHECK(rig.sim.Violations() == 0);
    }
    SUBCASE("ClearFaults frees both directions") {
        DeskRig rig;
        HitObstruction(rig, false);
        CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kFaultActive);
        CHECK(rig.ctl.ClearFaults(0xFFFF) == 0);
        CHECK(rig.ctl.GetSnapshot().active_faults == 0);
        CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);
        CHECK(rig.sim.Violations() == 0);
    }
    SUBCASE("a motor that still reports blocked does not stop the opposite motion at once") {
        DeskRig rig;
        StartMoving(rig, true);
        rig.sim.Faults(Side::kRight).blocked = true;
        rig.RunHeld(Source::kLocal, 600);
        REQUIRE(rig.Idle());
        REQUIRE(Active(rig, kFaultObstruction));
        REQUIRE(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);
        rig.RunHeld(Source::kLocal, 500);  // the old report is inside start_grace_ms
        CHECK(rig.Motion() == MotionState::kMovingDown);
        CHECK(rig.sim.Moving());
        rig.RunHeld(Source::kLocal, 1500);  // a report after the grace counts again
        CHECK(rig.Motion() == MotionState::kIdle);
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("faults: motor error and unknown state lock every key while they last") {
    for (const bool unknown : {false, true}) {
        for (const bool moving : {false, true}) {
            CAPTURE(unknown);
            CAPTURE(moving);
            DeskRig rig;
            if (moving) {
                StartMoving(rig, true);
            } else {
                REQUIRE(rig.Ready());
            }
            auto& faults = rig.sim.Faults(Side::kLeft);
            if (unknown) {
                faults.raw_state = 0x77;
            } else {
                faults.error = true;
            }
            rig.RunHeld(Source::kLocal, 500);
            const Snapshot s = rig.ctl.GetSnapshot();
            CHECK(s.active_faults == kFaultMotorError);
            CHECK(s.system == SystemState::kFault);
            CHECK(s.last_fault == 2);
            REQUIRE(rig.Idle());
            CHECK_FALSE(rig.sim.Moving());
            CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
            CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kFaultActive);
            CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kFaultActive);
            faults.error = false;
            faults.raw_state.reset();
            rig.Run(500);
            const Snapshot after = rig.ctl.GetSnapshot();
            CHECK(after.active_faults == 0);
            CHECK(after.latched_faults == kFaultMotorError);
            CHECK(after.system == SystemState::kReady);
            CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);
            CHECK(rig.sim.Violations() == 0);
        }
    }
}

TEST_CASE("faults: a one-sided jam stops by drift, the direction stays refused, the other way levels") {
    for (const bool up : {true, false}) {
        CAPTURE(up);
        DeskRig rig;  // default config: the jam is seen as drift first
        StartMoving(rig, up);
        rig.sim.Faults(Side::kRight).stuck = true;
        rig.RunHeld(Source::kLocal, 2500);
        CHECK(Active(rig, kFaultDrift));
        REQUIRE(rig.Idle());
        CHECK_FALSE(rig.sim.Moving());
        CHECK(rig.ctl.GetSnapshot().system == SystemState::kReady);  // not blocking
        CHECK(Request(rig, up, Source::kRemote) == Result::kFaultActive);
        const int32_t diff = rig.sim.Position(Side::kLeft) - rig.sim.Position(Side::kRight);
        for (int i = 0; i < 5; ++i) {  // pressing on adds nothing
            CHECK(Request(rig, up, Source::kLocal) == Result::kFaultActive);
            rig.Run(100);
        }
        CHECK(rig.sim.Position(Side::kLeft) - rig.sim.Position(Side::kRight) == diff);
        CHECK(rig.ctl.ClearFaults(0xFFFF) == kFaultDrift);  // the drift still exists
        CHECK(Request(rig, up, Source::kLocal) == Result::kFaultActive);

        // The other way brings the moving motor back to the frozen one.
        REQUIRE(Request(rig, !up, Source::kLocal) == Result::kAccepted);
        const bool levelled = sim::RunUntil(rig.clock, 3000, [&] { rig.ctl.Tick(); rig.ctl.RefreshHold(Source::kLocal, kHold); },
                                            [&] { return !Active(rig, kFaultDrift); });
        CHECK(levelled);
        rig.ctl.Stop(Source::kLocal, StopReason::kUser);
        REQUIRE(rig.Idle());
        CHECK(Request(rig, up, Source::kLocal) == Result::kAccepted);  // both directions free again
        rig.ctl.Stop(Source::kLocal, StopReason::kUser);
        REQUIRE(rig.Idle());
        CHECK(Request(rig, !up, Source::kLocal) == Result::kAccepted);
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("faults: drift found at standstill refuses nothing until a motion makes it worse") {
    DeskRig rig;
    REQUIRE(rig.Ready());
    rig.sim.SetPosition(Side::kRight, rig.sim.Position(Side::kLeft) - 300);
    rig.Run(300);
    REQUIRE(Active(rig, kFaultDrift));
    CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kFaultActive);
    rig.sim.Faults(Side::kRight).speed_percent = 40;  // going up the difference grows
    REQUIRE(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);
    rig.RunHeld(Source::kLocal, 2500);
    REQUIRE(rig.Idle());
    CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
    CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("faults: a desk jammed both ways is freed by the keys alone") {
    DeskConfig config;  // drift off: a blocked motor would otherwise be stopped by drift first
    config.max_drift_raw = 100000;
    DeskRig rig(0, {}, config);
    StartMoving(rig, true);
    rig.sim.Faults(Side::kRight).blocked = true;  // both motors: the desk does not move at all
    rig.sim.Faults(Side::kLeft).blocked = true;
    rig.RunHeld(Source::kLocal, 600);
    REQUIRE(rig.Idle());
    CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
    REQUIRE(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);
    rig.RunHeld(Source::kLocal, 2000);  // still jammed: down is hit as well
    REQUIRE(rig.Idle());
    CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kFaultActive);
    rig.sim.Faults(Side::kRight).blocked = false;  // the cause is gone
    rig.sim.Faults(Side::kLeft).blocked = false;
    REQUIRE(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);  // only the latest hit is refused
    rig.RunHeld(Source::kLocal, 600);
    CHECK(rig.sim.Moving());
    rig.ctl.Stop(Source::kLocal, StopReason::kUser);
    REQUIRE(rig.Idle());
    CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);  // no ClearFaults needed
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("faults: a new blocked report of the other motor stops at once, an old one does not hide it") {
    DeskConfig config;
    config.max_drift_raw = 100000;
    DeskRig rig(0, {}, config);
    StartMoving(rig, true);
    rig.sim.Faults(Side::kRight).blocked = true;
    rig.sim.Faults(Side::kLeft).blocked = true;
    rig.RunHeld(Source::kLocal, 600);
    REQUIRE(rig.Idle());
    REQUIRE(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);
    rig.RunHeld(Source::kLocal, 150);
    CHECK(rig.Motion() == MotionState::kMovingDown);  // both old reports are ignored
    rig.sim.Faults(Side::kLeft).blocked = false;      // the left report ends ...
    rig.RunHeld(Source::kLocal, 150);
    rig.sim.Faults(Side::kLeft).blocked = true;       // ... and a new one comes, inside start_grace_ms
    rig.RunHeld(Source::kLocal, 300);
    CHECK(rig.Motion() != MotionState::kMovingDown);
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("faults: lost LIN data and a failed startup are blocking faults with their own bits") {
    SUBCASE("lost data") {
        DeskRig rig;
        StartMoving(rig, true);
        rig.sim.Faults(Side::kRight).no_answer = true;
        rig.RunHeld(Source::kLocal, 1000);
        Snapshot s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == kFaultLinLost);
        CHECK(s.system == SystemState::kFault);
        CHECK(s.last_fault == 4);
        CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
        rig.sim.Faults(Side::kRight).no_answer = false;
        rig.RunHeld(Source::kLocal, 1000);
        s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == 0);
        CHECK(s.latched_faults == kFaultLinLost);
        CHECK(s.system == SystemState::kReady);
        CHECK(rig.sim.Violations() == 0);
    }
    SUBCASE("no motor found at startup") {
        DeskRig rig;
        rig.sim.Faults(Side::kLeft).absent = true;
        rig.sim.Faults(Side::kRight).absent = true;
        rig.Run(4000);
        Snapshot s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == kFaultStartup);
        CHECK(s.system == SystemState::kFault);
        CHECK(s.last_fault == 5);
        CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
        rig.sim.Faults(Side::kLeft).absent = false;
        rig.sim.Faults(Side::kRight).absent = false;
        REQUIRE(rig.Ready());
        s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == 0);
        CHECK(s.latched_faults == kFaultStartup);
    }
}

TEST_CASE("faults: a storage fault stops nothing, an internal fault blocks for good") {
    SUBCASE("storage") {
        DeskRig rig;
        StartMoving(rig, true);
        rig.ctl.ReportFault(kFaultStorage);
        rig.RunHeld(Source::kLocal, 500);
        CHECK(rig.Motion() == MotionState::kMovingUp);
        CHECK(rig.sim.Moving());
        const Snapshot s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == kFaultStorage);
        CHECK(s.latched_faults == kFaultStorage);
        CHECK(s.system == SystemState::kReady);
        CHECK(rig.ctl.ClearFaults(kFaultStorage) == 0);
        CHECK(rig.ctl.GetSnapshot().active_faults == 0);
    }
    SUBCASE("internal") {
        DeskRig rig;
        StartMoving(rig, true);
        rig.ctl.ReportFault(kFaultInternal);
        rig.RunHeld(Source::kLocal, 600);
        CHECK_FALSE(rig.sim.Moving());
        CHECK(rig.ctl.GetSnapshot().system == SystemState::kFault);
        CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);
        CHECK(rig.ctl.ClearFaults(0xFFFF) == kFaultInternal);
        CHECK(rig.ctl.GetSnapshot().active_faults == kFaultInternal);
        CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kFaultActive);
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("faults: events and last_fault follow the fault bits, an active fault is raised once") {
    DeskRig rig;
    REQUIRE(rig.Ready());
    Drain(rig);
    rig.ctl.ReportFault(kFaultStorage);
    rig.ctl.ReportFault(kFaultStorage);
    std::vector<DeskEvent> events = Drain(rig);
    int raised = 0;
    for (const DeskEvent& e : events) {
        raised += (e.type == DeskEventType::kFaultRaised && e.fault_code == 6) ? 1 : 0;
    }
    CHECK(raised == 1);
    CHECK(rig.ctl.GetSnapshot().last_fault == 6);
    rig.ctl.ClearFaults(kFaultStorage);
    CHECK(Has(Drain(rig), DeskEventType::kFaultCleared, 6));
    CHECK(rig.ctl.GetSnapshot().last_fault == 6);  // the last one raised stays
}

TEST_CASE("faults: normal motion, stops and full travel raise no fault at all") {
    for (const Source source : {Source::kLocal, Source::kRemote}) {
        DeskRig rig;
        REQUIRE(rig.Ready());
        Drain(rig);
        for (const bool up : {true, false}) {
            CAPTURE(up);
            REQUIRE(Request(rig, up, source) == Result::kAccepted);
            rig.RunHeld(source, 1500);  // a short motion, then a stop by the user
            CHECK(rig.ctl.Stop(source, StopReason::kUser));
            REQUIRE(rig.Idle());
            rig.Run(300);
        }
        for (const bool up : {true, false}) {
            CAPTURE(up);
            REQUIRE(Request(rig, up, source) == Result::kAccepted);
            rig.RunHeld(source, 20000);  // to the limit and on pressing
            CHECK(rig.Motion() == MotionState::kIdle);
            CHECK_FALSE(rig.sim.HitEndStop());
            rig.Run(300);
        }
        const Snapshot s = rig.ctl.GetSnapshot();
        CHECK(s.active_faults == 0);
        CHECK(s.latched_faults == 0);
        CHECK(s.last_fault == 0);
        CHECK(rig.sim.Violations() == 0);
    }
}
