// Clock under test control, and helpers that run an object in 1 ms steps.
#pragma once

#include <cstdint>

#include "bekantx/ports.hpp"

namespace bekantx::sim {

class FakeClock final : public port::IClock {
public:
    explicit FakeClock(uint32_t start_ms = 0) : now_(start_ms) {}
    uint32_t NowMs() const override { return now_; }
    void Advance(uint32_t ms) { now_ += ms; }  // wraps like the real one

private:
    uint32_t now_;
};

// Calls tick() once per millisecond for `ms` milliseconds.
template <typename TickFn>
void RunFor(FakeClock& clock, uint32_t ms, TickFn&& tick) {
    for (uint32_t i = 0; i < ms; ++i) {
        clock.Advance(1);
        tick();
    }
}

// Same, but stops as soon as done() is true. Returns false after timeout_ms.
template <typename TickFn, typename DoneFn>
bool RunUntil(FakeClock& clock, uint32_t timeout_ms, TickFn&& tick, DoneFn&& done) {
    for (uint32_t i = 0; i < timeout_ms; ++i) {
        if (done()) {
            return true;
        }
        clock.Advance(1);
        tick();
    }
    return done();
}

}  // namespace bekantx::sim
