// Up, down and stop of DeskController against the simulated desk.
#include <doctest/doctest.h>

#include "rig.hpp"

using namespace bekantx;
using namespace bekantx::desk;
using lin::MotorCommand;
using lin::Side;
using test::DeskRig;

namespace {

constexpr uint32_t kHold = 300;

// Starts a held local motion and waits until the desk really moves.
void StartMoving(DeskRig& rig, bool up, Source source = Source::kLocal) {
    REQUIRE(rig.Ready());
    REQUIRE((up ? rig.ctl.MoveUp(source, kHold) : rig.ctl.MoveDown(source, kHold)) == Result::kAccepted);
    sim::RunUntil(rig.clock, 1500, [&] { rig.ctl.Tick(); rig.ctl.RefreshHold(source, kHold); },
                  [&] { return rig.sim.Moving(); });
    REQUIRE(rig.sim.Moving());
}

bool Sent(const DeskRig& rig, MotorCommand command, size_t from = 0) {
    const auto& commands = rig.sim.Commands();
    for (size_t i = from; i < commands.size(); ++i) {
        if (commands[i].command == command) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("desk: start-up ends in kReady with a valid position") {
    DeskRig rig;
    CHECK(rig.ctl.GetSnapshot().system == SystemState::kBoot);
    rig.Run(1);
    CHECK(rig.ctl.GetSnapshot().system == SystemState::kStartup);
    REQUIRE(rig.Ready());
    const Snapshot s = rig.ctl.GetSnapshot();
    CHECK(s.position_valid);
    CHECK(s.position == (2000 - 162));  // 10 raw steps per mm: 1 step = 0.1 mm
    CHECK(s.upper_limit == 6537 - 162);
    CHECK(s.motion == MotionState::kIdle);
    CHECK(rig.ctl.CompletedCycles() > 0);
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("desk: up and down move while held and stop on release") {
    for (const bool up : {true, false}) {
        CAPTURE(up);
        DeskRig rig;
        REQUIRE(rig.Ready());
        const int32_t before = rig.sim.Position(Side::kLeft);
        REQUIRE((up ? rig.ctl.MoveUp(Source::kLocal, kHold) : rig.ctl.MoveDown(Source::kLocal, kHold)) ==
                Result::kAccepted);
        rig.RunHeld(Source::kLocal, 2000);
        CHECK(rig.sim.Moving());
        CHECK(rig.Motion() == (up ? MotionState::kMovingUp : MotionState::kMovingDown));
        const int32_t travelled = up ? rig.sim.Position(Side::kLeft) - before : before - rig.sim.Position(Side::kLeft);
        CHECK(travelled > 300);
        rig.Run(kHold + 200);  // no more refresh: the controller must stop by itself
        REQUIRE(rig.Idle());
        rig.Run(500);
        CHECK_FALSE(rig.sim.Moving());
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("desk: hold expires for local and remote, and only the owner extends it") {
    for (const Source source : {Source::kLocal, Source::kRemote}) {
        CAPTURE(static_cast<int>(source));
        DeskRig rig;
        REQUIRE(rig.Ready());
        REQUIRE(rig.ctl.MoveUp(source, 300) == Result::kAccepted);
        const Source other = source == Source::kLocal ? Source::kRemote : Source::kLocal;
        for (int i = 0; i < 20; ++i) {
            rig.ctl.RefreshHold(other, 1000);  // not the owner: must not extend
            rig.Run(50);
        }
        CHECK(rig.Motion() != MotionState::kMovingUp);
        REQUIRE(rig.Idle());
        rig.Run(1000);
        CHECK_FALSE(rig.sim.Moving());
        CHECK(Sent(rig, MotorCommand::kStop));
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("desk: Stop at every slot of the cycle leaves stop or idle as next command") {
    for (uint32_t offset = 0; offset < 100; offset += 1) {
        CAPTURE(offset);
        DeskRig rig;
        StartMoving(rig, true);
        rig.RunHeld(Source::kLocal, 0);
        rig.Run(offset);
        const uint32_t stop_time = rig.clock.NowMs();
        const size_t before = rig.sim.Commands().size();
        CHECK(rig.ctl.Stop(Source::kLocal, StopReason::kUser));
        CHECK(rig.Motion() == MotionState::kStopping);
        rig.Run(250);
        // A frame that was already on the bus when Stop() was called may still arrive: one frame time.
        bool checked = false;
        for (size_t i = before; i < rig.sim.Commands().size() && !checked; ++i) {
            const auto& rec = rig.sim.Commands()[i];
            if (rec.time_ms > stop_time + 8) {
                CHECK((rec.command == MotorCommand::kStop || rec.command == MotorCommand::kIdle));
                checked = true;
            }
        }
        CHECK(checked);
        REQUIRE(rig.Idle());
        rig.Run(600);
        CHECK_FALSE(rig.sim.Moving());
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("desk: the opposite direction only stops, nothing starts by itself") {
    DeskRig rig;
    StartMoving(rig, true);
    CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kNotReady);
    CHECK(rig.Motion() == MotionState::kStopping);
    CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kNotReady);  // still braking
    CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kNotReady);
    const size_t before = rig.sim.Commands().size();
    REQUIRE(rig.Idle());
    rig.Run(2000);
    CHECK_FALSE(rig.sim.Moving());
    CHECK_FALSE(Sent(rig, MotorCommand::kDown, before));
    CHECK(rig.Motion() == MotionState::kIdle);
    CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kAccepted);  // a new press works
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("desk: a remote stop with kNetworkLost ends a local motion") {
    DeskRig rig;
    StartMoving(rig, true, Source::kLocal);
    CHECK(rig.ctl.Stop(Source::kRemote, StopReason::kNetworkLost));
    rig.RunHeld(Source::kLocal, 100);  // the local key keeps refreshing, to no effect
    REQUIRE(rig.Idle());
    rig.Run(600);
    CHECK_FALSE(rig.sim.Moving());
    CHECK_FALSE(rig.ctl.Stop(Source::kRemote, StopReason::kNetworkLost));  // nothing moving: still allowed
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("desk: local has priority over remote in both orders") {
    SUBCASE("override stops a remote motion and refuses further remote requests") {
        DeskRig rig;
        StartMoving(rig, true, Source::kRemote);
        rig.ctl.SetLocalOverride(true);
        CHECK(rig.Motion() == MotionState::kStopping);
        REQUIRE(rig.Idle());
        CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kLocalOverride);
        CHECK(rig.ctl.GetSnapshot().local_override);
        rig.ctl.SetLocalOverride(false);
        CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kAccepted);
        CHECK(rig.sim.Violations() == 0);
    }
    SUBCASE("a local request in the same direction takes over, the opposite one stops") {
        DeskRig rig;
        StartMoving(rig, true, Source::kRemote);
        CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);
        CHECK(rig.ctl.GetSnapshot().motion_source == Source::kLocal);
        CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kLocalOverride);
        rig.ctl.RefreshHold(Source::kRemote, 5000);  // no longer the owner
        CHECK(rig.ctl.MoveDown(Source::kRemote, kHold) == Result::kLocalOverride);
        CHECK(rig.ctl.MoveDown(Source::kLocal, kHold) == Result::kNotReady);
        REQUIRE(rig.Idle());
        CHECK(rig.sim.Violations() == 0);
    }
    SUBCASE("a local motion refuses remote requests") {
        DeskRig rig;
        StartMoving(rig, false, Source::kLocal);
        CHECK(rig.ctl.MoveDown(Source::kRemote, kHold) == Result::kLocalOverride);
        CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kLocalOverride);
        CHECK(rig.Motion() == MotionState::kMovingDown);
    }
}

TEST_CASE("desk: both limits are respected and a request into a limit is refused") {
    for (const bool up : {true, false}) {
        CAPTURE(up);
        sim::SimConfig cfg;
        cfg.start_position = up ? 6300 : 400;
        DeskRig rig(0, cfg);
        REQUIRE(rig.Ready());
        REQUIRE((up ? rig.ctl.MoveUp(Source::kLocal, kHold) : rig.ctl.MoveDown(Source::kLocal, kHold)) ==
                Result::kAccepted);
        rig.RunHeld(Source::kLocal, 12000);
        CHECK(rig.Motion() == MotionState::kIdle);
        CHECK_FALSE(rig.sim.HitEndStop());
        const Snapshot s = rig.ctl.GetSnapshot();
        CHECK(((s.limit_flags & (up ? kLimitUpper : kLimitLower)) != 0));
        CHECK((up ? rig.ctl.MoveUp(Source::kLocal, kHold) : rig.ctl.MoveDown(Source::kLocal, kHold)) ==
              Result::kAtLimit);
        rig.Run(500);
        CHECK_FALSE(rig.sim.Moving());
        DeskEvent e;
        bool complete = false;
        while (rig.ctl.PopEvent(e)) {
            complete = complete || e.type == DeskEventType::kMotionComplete;
        }
        CHECK(complete);
        CHECK(rig.sim.Violations() == 0);
    }
}

TEST_CASE("desk: invalid limits give kRestricted, only local motion, no limit stop by us") {
    sim::SimConfig cfg;
    cfg.lower_limit = {6600, 6600};
    cfg.upper_limit = {100, 100};
    DeskRig rig(0, cfg);
    REQUIRE(rig.RunUntil(5000, [](DeskRig& r) { return r.ctl.GetSnapshot().system == SystemState::kRestricted; }));
    CHECK_FALSE(rig.ctl.GetSnapshot().position_valid);
    CHECK(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kRestricted);
    CHECK(rig.ctl.MoveDown(Source::kRemote, kHold) == Result::kRestricted);
    CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);
    rig.RunHeld(Source::kLocal, 1000);
    CHECK(rig.sim.Moving());
    rig.Run(kHold + 200);
    REQUIRE(rig.Idle());
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("desk: missing motor answers end the motion and it does not resume") {
    DeskRig rig;
    StartMoving(rig, true);
    rig.sim.Faults(Side::kRight).no_answer = true;
    rig.RunHeld(Source::kLocal, 1000);
    CHECK(rig.Motion() != MotionState::kMovingUp);
    CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kFaultActive);  // kFaultLinLost blocks
    rig.sim.Faults(Side::kRight).no_answer = false;
    rig.RunHeld(Source::kLocal, 2000);  // data is back and the key is still pressed
    CHECK_FALSE(rig.sim.Moving());
    CHECK(rig.Motion() == MotionState::kIdle);
    DeskEvent e;
    bool aborted = false;
    while (rig.ctl.PopEvent(e)) {
        aborted = aborted || e.type == DeskEventType::kMotionAborted;
    }
    CHECK(aborted);
    CHECK(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);  // only a new request moves again
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("desk: a clock wrap during a held motion changes nothing") {
    DeskRig rig(0xFFFFFFFFU - 3000U);
    REQUIRE(rig.Ready());
    REQUIRE(rig.ctl.MoveUp(Source::kRemote, kHold) == Result::kAccepted);
    const uint32_t start = rig.clock.NowMs();
    rig.RunHeld(Source::kRemote, 4000);
    CHECK(rig.clock.NowMs() < start);  // wrapped
    CHECK(rig.Motion() == MotionState::kMovingUp);
    CHECK(rig.sim.Moving());
    rig.Run(kHold + 200);  // expiry after the wrap
    REQUIRE(rig.Idle());
    CHECK(rig.sim.Violations() == 0);
}

TEST_CASE("desk: events are bounded, oldest dropped, and unimplemented requests are refused") {
    DeskRig rig;
    REQUIRE(rig.Ready());
    CHECK(rig.ctl.MoveTo(Source::kLocal, 1000, 0) == Result::kNotReady);
    CHECK(rig.ctl.StartCalibration(Source::kLocal, 0) == Result::kNotReady);
    for (int i = 0; i < 6; ++i) {  // each cycle makes several state changes, nobody pops
        REQUIRE(rig.ctl.MoveUp(Source::kLocal, kHold) == Result::kAccepted);
        rig.Run(100);
        rig.ctl.Stop(Source::kLocal, StopReason::kUser);
        REQUIRE(rig.Idle());
    }
    int count = 0;
    DeskEvent e;
    while (rig.ctl.PopEvent(e)) {
        ++count;
    }
    CHECK(count == 8);
    rig.ctl.ReportFault(kFaultStorage);
    CHECK(rig.ctl.GetSnapshot().latched_faults == kFaultStorage);
    CHECK(rig.ctl.ClearFaults(kFaultStorage) == 0);
}

TEST_CASE("desk: silent motors near a limit do not make the stop come too late") {
    for (const bool up : {true, false}) {
        for (const bool both : {false, true}) {
            for (int distance = 400; distance >= 100; distance -= 20) {
                CAPTURE(up);
                CAPTURE(both);
                CAPTURE(distance);
                sim::SimConfig cfg;
                cfg.start_position = up ? 6000 : 700;
                DeskRig rig(0, cfg);
                REQUIRE(rig.Ready());
                REQUIRE((up ? rig.ctl.MoveUp(Source::kLocal, kHold) : rig.ctl.MoveDown(Source::kLocal, kHold)) ==
                        Result::kAccepted);
                const int32_t trigger = up ? 6537 - distance : 162 + distance;
                const bool reached = sim::RunUntil(
                    rig.clock, 6000, [&] { rig.ctl.Tick(); rig.ctl.RefreshHold(Source::kLocal, kHold); },
                    [&] { const int32_t p = rig.sim.Position(Side::kLeft); return up ? p >= trigger : p <= trigger; });
                REQUIRE(reached);
                // Silent for three cycles: still within max_missed_cycles, the motion goes on.
                rig.sim.Faults(Side::kRight).no_answer = true;
                rig.sim.Faults(Side::kLeft).no_answer = both;
                rig.RunHeld(Source::kLocal, 250);
                rig.sim.Faults(Side::kRight).no_answer = false;
                rig.sim.Faults(Side::kLeft).no_answer = false;
                rig.RunHeld(Source::kLocal, 3000);
                rig.Run(kHold + 200);
                REQUIRE(rig.Idle());
                rig.Run(600);
                CHECK_FALSE(rig.sim.HitEndStop());
                CHECK_FALSE(rig.sim.Moving());
                CHECK(rig.sim.Violations() == 0);
            }
        }
    }
}
