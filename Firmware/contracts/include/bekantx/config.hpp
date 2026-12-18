// Tunable parameters of the primary controller (FR-019). Values marked ASSUMPTION have not been
// measured on a real desk; see Vault/Offene Punkte.md.
#pragma once

#include <cstdint>

namespace bekantx::desk {

struct DeskConfig {
    // Position model. ASSUMPTION: 10 raw steps per millimetre, raw 0 = 600 mm above the floor
    // (constants of the public LYFT project).
    int32_t raw_per_mm = 10;
    int32_t height_at_raw_zero_0_1mm = 6000;

    // Automatic motion.
    int32_t target_tolerance_0_1mm = 100;   // +-10 mm, decision of 2026-12-17
    int32_t slow_distance_raw = 140;        // ASSUMPTION: start of the slow approach (LYFT mk2)
    uint32_t slow_cycles = 3;               // ASSUMPTION

    // Limits: motion stops this far before the limit reported by the motors.
    int32_t limit_margin_raw = 20;          // ASSUMPTION

    // Obstruction and fault detection.
    uint32_t progress_timeout_ms = 600;     // ASSUMPTION: no position change while a motion runs
    int32_t progress_min_raw = 5;           // ASSUMPTION: smallest change that counts as progress
    uint32_t start_grace_ms = 800;          // ASSUMPTION: motors may need this long to start
    int32_t max_drift_raw = 150;            // ASSUMPTION: left/right difference (15 mm)
    int32_t drift_growth_raw = 20;          // ASSUMPTION: a local motion started with too much drift stops when
                                            // the difference grows by more than this (2 mm)
    uint8_t max_missed_cycles = 3;          // motor answers missing in a row before kFaultLinLost
    uint32_t motion_timeout_ms = 60000;     // longest single motion
    uint32_t calibration_timeout_ms = 90000;

    // LIN schedule. ASSUMPTION: LYFT mk2 uses 5 ms slots and 20 slots per cycle.
    uint32_t lin_slot_ms = 5;
    uint8_t lin_slots_per_cycle = 20;
    uint32_t startup_retry_ms = 1000;
};

struct UiConfig {
    uint32_t debounce_ms = 20;
    uint32_t hold_refresh_ms = 200;     // hold given to a key-driven motion, refreshed every tick
    uint32_t store_press_ms = 3000;     // hold M1..M4 to store
    uint32_t calibrate_press_ms = 5000; // hold up + down to calibrate
};

}  // namespace bekantx::desk
