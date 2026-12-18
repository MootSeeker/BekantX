// Motion controller of the desk: up, down, stop, limits and the priority between local and remote.
// Owns the LIN master. Faults, automatic motion and calibration are later steps.
//
// Threading: main loop only, Tick() at least once per millisecond, never blocks.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "bekantx/config.hpp"
#include "bekantx/desk_api.hpp"
#include "bekantx/ports.hpp"
#include "lin/lin_master.hpp"

namespace bekantx::desk {

class DeskController final : public IDeskController {
public:
    DeskController(port::ILinPort& port, port::IClock& clock, const DeskConfig& config = {});

    void Tick();
    uint32_t CompletedCycles() const { return master_.CompletedCycles(); }

    Result MoveUp(Source source, uint32_t hold_ms) override { return Move(MotionState::kMovingUp, source, hold_ms); }
    Result MoveDown(Source source, uint32_t hold_ms) override { return Move(MotionState::kMovingDown, source, hold_ms); }
    Result MoveTo(Source, int32_t, uint32_t) override { return Result::kNotReady; }
    Result StartCalibration(Source, uint32_t) override { return Result::kNotReady; }
    void RefreshHold(Source source, uint32_t hold_ms) override;
    bool Stop(Source, StopReason) override { return BeginStop(false); }
    void SetLocalOverride(bool active) override;
    uint16_t ClearFaults(uint16_t mask) override;
    void ReportFault(uint16_t fault_bit) override;
    Snapshot GetSnapshot() const override;
    bool PopEvent(DeskEvent& out) override;

private:
    static constexpr size_t kEventCapacity = 8;

    Result Move(MotionState direction, Source source, uint32_t hold_ms);
    bool BeginStop(bool limit_reached);
    void OnMotorData();
    void UpdateSystem();
    void SetMotion(MotionState motion);
    void Push(DeskEventType type, uint16_t code = 0);

    // Fault bookkeeping. Raise() stops nothing by itself; callers stop a motion where needed.
    void Raise(uint16_t bit);
    void Clear(uint16_t bit);
    void EvaluateLin();
    void EvaluateMotorFaults(bool may_stop);
    void EvaluateMotion();
    void Obstruct();
    bool BlockedAt(size_t index) const;
    void Refuse(bool drift);
    void ReleaseRefusal();
    int32_t Drift() const { return MaxRaw() - MinRaw(); }
    bool Moving() const { return motion_ == MotionState::kMovingUp || motion_ == MotionState::kMovingDown; }

    int32_t MinRaw() const;
    int32_t MaxRaw() const;
    int32_t LowerRaw() const;
    int32_t UpperRaw() const;
    bool LimitsValid() const;
    bool AtUpper(int32_t extra = 0) const { return MaxRaw() + config_.limit_margin_raw + extra >= UpperRaw(); }
    bool AtLower(int32_t extra = 0) const { return MinRaw() <= LowerRaw() + config_.limit_margin_raw + extra; }
    int32_t ToTenthMm(int32_t raw) const;

    const DeskConfig config_;
    port::IClock& clock_;
    lin::LinMaster master_;

    bool started_ = false;
    bool data_ok_ = false;
    SystemState system_ = SystemState::kBoot;
    MotionState motion_ = MotionState::kIdle;
    Source source_ = Source::kNone;
    bool local_override_ = false;
    uint32_t hold_deadline_ = 0;
    uint16_t latched_faults_ = 0;
    uint16_t active_faults_ = 0;
    FaultCode last_fault_ = 0;
    bool data_was_good_ = false;
    bool startup_failed_ = false;

    // Per motion, set when a motion starts.
    uint32_t motion_start_ = 0;
    std::array<bool, 2> blocked_stale_{};  // this motor already reported kBlocked when the motion started
    bool progress_armed_ = false;
    std::array<int32_t, 2> progress_ref_{};
    std::array<uint32_t, 2> progress_time_{};
    int32_t drift_start_ = 0;         // left/right difference at the start of the motion
    int32_t ack_ref_ = 0;             // mean position at the start, to see that the desk really moved away
    // Only ONE direction is refused (1 up, 2 down), so keys alone can always free a desk jammed both ways.
    uint8_t refused_ = 0;             // 0 none; the latest direction that was stopped by a fault
    bool refused_by_drift_ = false;   // the refusal also waits for the drift to end
    bool moved_away_ = false;         // the desk really moved the other way since the refusal
    uint32_t seen_data_count_ = 0;
    int32_t last_mean_raw_ = 0;  // at the last cycle with both answers correct
    int32_t travel_raw_ = 0;     // estimated travel per cycle
    uint32_t cycles_since_good_ = 0;

    // Command sequence: 0xC4 for one cycle, then the motion command. A stop sends 0x84 once, then idle.
    bool announcing_ = false;
    uint32_t announce_base_ = 0;
    bool stop_sent_ = false;
    uint32_t stop_base_ = 0;

    std::array<DeskEvent, kEventCapacity> events_{};
    size_t event_head_ = 0;
    size_t event_count_ = 0;
};

}  // namespace bekantx::desk
