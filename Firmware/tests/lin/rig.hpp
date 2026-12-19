// LIN master connected to the simulated desk.
#pragma once

#include <cstdint>

#include "bekantx/config.hpp"
#include "lin/lin_master.hpp"
#include "sim/fake_clock.hpp"
#include "sim/simulated_desk.hpp"

namespace bekantx::test {

struct Rig {
    sim::FakeClock clock;
    desk::DeskConfig config;
    sim::SimulatedDesk desk;
    lin::LinMaster master;

    explicit Rig(uint32_t start_ms = 0, const sim::SimConfig& sim = {}, const desk::DeskConfig& desk_config = {})
        : clock(start_ms), config(desk_config), desk(clock, sim), master(desk, clock, config) {}

    void Run(uint32_t ms) {
        sim::RunFor(clock, ms, [this] { master.Tick(); });
    }
    bool RunToPhase(lin::Phase phase, uint32_t timeout_ms = 3000) {
        return sim::RunUntil(clock, timeout_ms, [this] { master.Tick(); },
                             [&] { return master.CurrentPhase() == phase; });
    }
    // Up to and including the evaluation of the next pair of motor answers.
    bool NextMotorData() {
        const uint32_t before = master.MotorDataCount();
        return sim::RunUntil(clock, 300, [this] { master.Tick(); },
                             [&] { return master.MotorDataCount() != before; });
    }
};

}  // namespace bekantx::test
