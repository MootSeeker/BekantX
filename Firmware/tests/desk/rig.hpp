// DeskController connected to the simulated desk.
#pragma once

#include <cstdint>

#include "bekantx/config.hpp"
#include "desk/desk_controller.hpp"
#include "sim/fake_clock.hpp"
#include "sim/simulated_desk.hpp"

namespace bekantx::test {

struct DeskRig {
    sim::FakeClock clock;
    sim::SimulatedDesk sim;
    desk::DeskController ctl;

    explicit DeskRig(uint32_t start_ms = 0, const sim::SimConfig& cfg = {}, const desk::DeskConfig& dcfg = {})
        : clock(start_ms), sim(clock, cfg), ctl(sim, clock, dcfg) {}

    void Run(uint32_t ms) {
        sim::RunFor(clock, ms, [this] { ctl.Tick(); });
    }
    // Runs and refreshes the hold of `source` every 50 ms.
    void RunHeld(desk::Source source, uint32_t ms, uint32_t hold = 200) {
        for (uint32_t i = 0; i < ms; i += 50) {
            ctl.RefreshHold(source, hold);
            Run(50);
        }
    }
    bool RunUntil(uint32_t timeout_ms, bool (*done)(DeskRig&)) {
        return sim::RunUntil(clock, timeout_ms, [this] { ctl.Tick(); }, [&] { return done(*this); });
    }
    bool Ready() {
        return RunUntil(5000, [](DeskRig& r) { return r.ctl.GetSnapshot().system == desk::SystemState::kReady; });
    }
    bool Idle(uint32_t timeout_ms = 3000) {
        return RunUntil(timeout_ms, [](DeskRig& r) {
            return r.ctl.GetSnapshot().motion == desk::MotionState::kIdle;
        });
    }
    bool DeskMoving(uint32_t timeout_ms = 1500) {
        return RunUntil(timeout_ms, [](DeskRig& r) { return r.sim.Moving(); });
    }
    desk::MotionState Motion() const { return ctl.GetSnapshot().motion; }
};

}  // namespace bekantx::test
