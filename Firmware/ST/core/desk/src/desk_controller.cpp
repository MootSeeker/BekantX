#include "desk/desk_controller.hpp"

#include <algorithm>
#include <cstdlib>

namespace bekantx::desk {

namespace {

using lin::MotorCommand;
using lin::MotorState;
using lin::Side;

// Wrap-safe: valid while the deadline is less than 2^31 ms away.
bool Expired(uint32_t now, uint32_t deadline) { return static_cast<int32_t>(now - deadline) >= 0; }

bool IsRunning(MotorState state) {
    return state == MotorState::kMoving || state == MotorState::kMovingSlow || state == MotorState::kCalibrating;
}

}  // namespace

DeskController::DeskController(port::ILinPort& port, port::IClock& clock, const DeskConfig& config)
    : config_(config), clock_(clock), master_(port, clock, config_) {}

// --- Raw positions ------------------------------------------------------------------------------------

int32_t DeskController::MinRaw() const {
    return std::min(master_.Motor(Side::kLeft).position, master_.Motor(Side::kRight).position);
}
int32_t DeskController::MaxRaw() const {
    return std::max(master_.Motor(Side::kLeft).position, master_.Motor(Side::kRight).position);
}
// Conservative: the tighter limit of the two motors.
int32_t DeskController::LowerRaw() const {
    return std::max(master_.Limits(Side::kLeft).lower, master_.Limits(Side::kRight).lower);
}
int32_t DeskController::UpperRaw() const {
    return std::min(master_.Limits(Side::kLeft).upper, master_.Limits(Side::kRight).upper);
}
bool DeskController::LimitsValid() const {
    return master_.Limits(Side::kLeft).valid && master_.Limits(Side::kRight).valid && LowerRaw() < UpperRaw();
}
int32_t DeskController::ToTenthMm(int32_t raw) const {
    return raw * 10 / (config_.raw_per_mm > 0 ? config_.raw_per_mm : 1);
}

// --- Tick -----------------------------------------------------------------------------------------------

void DeskController::Tick() {
    started_ = true;
    // The hold is judged before LIN runs, so an expired hold never leaves in another motion command.
    if (Moving() && Expired(clock_.NowMs(), hold_deadline_)) {
        BeginStop(false);
    }
    master_.Tick();
    if (master_.CurrentPhase() == lin::Phase::kStartup || master_.CurrentPhase() == lin::Phase::kRetryWait) {
        data_ok_ = false;  // the master dropped all motor data when it restarted
    }

    const lin::Phase phase = master_.CurrentPhase();
    if (motion_ != MotionState::kIdle && phase != lin::Phase::kRunning && phase != lin::Phase::kReleasing) {
        // The LIN master restarted: it dropped every command, and an old motion must never resume.
        announcing_ = false;
        SetMotion(MotionState::kIdle);
    }

    const lin::SentCommand& sent = master_.LastSent();
    if (announcing_ && sent.count != announce_base_ && sent.command == MotorCommand::kAnnounce) {
        announcing_ = false;
        const bool up = motion_ == MotionState::kMovingUp;
        master_.SetCommand(up ? MotorCommand::kUp : MotorCommand::kDown,
                           static_cast<uint16_t>(up ? MinRaw() : MaxRaw()));
    }
    if (motion_ == MotionState::kStopping && !stop_sent_ && sent.count != stop_base_ &&
        sent.command == MotorCommand::kStop) {
        stop_sent_ = true;
        master_.SetIdle();
    }
    if (master_.MotorDataCount() != seen_data_count_) {
        seen_data_count_ = master_.MotorDataCount();
        OnMotorData();
    }
    EvaluateLin();
    UpdateSystem();
}

// Once per LIN cycle, after both motor answers were evaluated.
void DeskController::OnMotorData() {
    const lin::MotorStatus& left = master_.Motor(Side::kLeft);
    const lin::MotorStatus& right = master_.Motor(Side::kRight);
    // Travel per cycle, estimated only from cycles where both answers are correct: a missing answer
    // leaves a stale position, which would make the desk look slower exactly when it is further along.
    // After a gap the distance is divided by the cycles it spans, so a gap does not look like speed.
    if (left.valid && right.valid) {
        const int32_t mean = (MinRaw() + MaxRaw()) / 2;
        travel_raw_ = std::abs(mean - last_mean_raw_) / static_cast<int32_t>(cycles_since_good_ + 1U);
        last_mean_raw_ = mean;
        cycles_since_good_ = 0;
    } else if (cycles_since_good_ < UINT32_MAX) {
        ++cycles_since_good_;
    }
    const int32_t missed = std::max(left.missed, right.missed);
    data_ok_ = left.has_data && right.has_data && left.missed <= config_.max_missed_cycles &&
               right.missed <= config_.max_missed_cycles;

    EvaluateMotorFaults(true);
    if (Moving()) {
        EvaluateMotion();
    }
    if (Moving() && !data_ok_) {
        BeginStop(false);  // the motion is dropped for good; kStopping ends only with data again
        return;
    }
    if (motion_ == MotionState::kStopping) {
        // Anything but a moving state counts as standstill here.
        if (stop_sent_ && data_ok_ && left.valid && right.valid && !IsRunning(left.state) &&
            !IsRunning(right.state)) {
            SetMotion(MotionState::kIdle);
        }
        return;
    }
    if (!Moving()) {
        return;
    }
    // Without valid limits there is no limit stop by us; the motors' own limit applies.
    // The margin alone is too small: detection lags one cycle and braking takes about another, so the
    // distance travelled per cycle is added twice, plus once for every cycle without an answer.
    const int32_t lookahead = (2 + missed) * travel_raw_;
    if (LimitsValid() && (motion_ == MotionState::kMovingUp ? AtUpper(lookahead) : AtLower(lookahead))) {
        BeginStop(true);
        return;
    }
    if (!announcing_) {  // the position field follows the desk: lower motor going up, higher going down
        const bool up = motion_ == MotionState::kMovingUp;
        master_.SetCommand(up ? MotorCommand::kUp : MotorCommand::kDown,
                           static_cast<uint16_t>(up ? MinRaw() : MaxRaw()));
    }
}

void DeskController::UpdateSystem() {
    SystemState next = SystemState::kBoot;
    if (started_) {
        if ((active_faults_ & kBlockingFaults) != 0) {
            next = SystemState::kFault;
        } else if (master_.CurrentPhase() != lin::Phase::kRunning || !data_ok_) {
            next = SystemState::kStartup;
        } else {
            next = LimitsValid() ? SystemState::kReady : SystemState::kRestricted;
        }
    }
    if (next != system_) {
        system_ = next;
        Push(DeskEventType::kStateChanged);
    }
}

// --- Requests -------------------------------------------------------------------------------------------

Result DeskController::Move(MotionState direction, Source source, uint32_t hold_ms) {
    if ((active_faults_ & kBlockingFaults) != 0) {
        return Result::kFaultActive;
    }
    if (motion_ == MotionState::kStopping) {
        return Result::kNotReady;
    }
    if (system_ != SystemState::kReady && system_ != SystemState::kRestricted) {
        return Result::kNotReady;
    }
    const bool local = source == Source::kLocal;  // anything else is treated as remote
    if (!local && system_ == SystemState::kRestricted) {
        return Result::kRestricted;
    }
    if (!local && (local_override_ || (motion_ != MotionState::kIdle && source_ == Source::kLocal))) {
        return Result::kLocalOverride;
    }
    const uint32_t now = clock_.NowMs();
    const bool up = direction == MotionState::kMovingUp;
    if (motion_ == MotionState::kIdle) {
        // The direction stopped by the latest obstruction or drift stays refused for everybody. Remote motion waits until the
        // obstruction or the drift is acknowledged or gone.
        if (refused_ == (up ? 1U : 2U) ||
            (!local && (active_faults_ & (kFaultObstruction | kFaultDrift)) != 0)) {
            return Result::kFaultActive;
        }
    }
    if (motion_ != MotionState::kIdle) {
        if (motion_ != direction) {
            BeginStop(false);  // never reverse on our own
            return Result::kNotReady;
        }
        source_ = source;  // same direction: refresh, and a local request takes over from a remote one
        hold_deadline_ = now + hold_ms;
        return Result::kAccepted;
    }
    if (LimitsValid() && (up ? AtUpper() : AtLower())) {
        return Result::kAtLimit;
    }
    if (!master_.SetCommand(MotorCommand::kAnnounce, static_cast<uint16_t>(MinRaw()))) {
        return Result::kNotReady;
    }
    announcing_ = true;
    motion_start_ = now;
    // A motor that still reports kBlocked at standstill would stop the opposite motion at once, so its
    // old report is ignored until it goes away or start_grace_ms passed (judged per motor, so a new report
    // of the other side counts at once). Otherwise the desk could not be freed.
    blocked_stale_ = {BlockedAt(0), BlockedAt(1)};
    progress_armed_ = false;
    drift_start_ = Drift();
    ack_ref_ = (MinRaw() + MaxRaw()) / 2;
    announce_base_ = master_.LastSent().count;
    source_ = source;
    hold_deadline_ = now + hold_ms;
    SetMotion(direction);
    return Result::kAccepted;
}

void DeskController::RefreshHold(Source source, uint32_t hold_ms) {
    if (Moving() && source == source_) {
        hold_deadline_ = clock_.NowMs() + hold_ms;
    }
}

// Returns true if a motion was running. A stop is also what ends a motion at a limit or after lost data.
bool DeskController::BeginStop(bool limit_reached) {
    if (!Moving()) {
        return false;
    }
    Push(limit_reached ? DeskEventType::kMotionComplete : DeskEventType::kMotionAborted);
    announcing_ = false;
    stop_sent_ = false;
    stop_base_ = master_.LastSent().count;
    SetMotion(MotionState::kStopping);
    if (!master_.SetCommand(MotorCommand::kStop, static_cast<uint16_t>(MinRaw()))) {
        SetMotion(MotionState::kIdle);  // LIN is restarting: nothing is on the bus to stop
    }
    return true;
}

void DeskController::SetLocalOverride(bool active) {
    local_override_ = active;
    if (active && Moving() && source_ != Source::kLocal) {
        BeginStop(false);
    }
}

uint16_t DeskController::ClearFaults(uint16_t mask) {
    const uint16_t acknowledged = static_cast<uint16_t>(mask & active_faults_ & ~kBlockingFaults);
    for (uint32_t bit = 1; bit <= 0x8000U; bit <<= 1) {
        if ((acknowledged & bit) != 0) {
            Clear(static_cast<uint16_t>(bit));
        }
    }
    // A blocking fault whose condition still exists stays latched.
    latched_faults_ = static_cast<uint16_t>((latched_faults_ & ~mask) | (active_faults_ & kBlockingFaults));
    if ((acknowledged & kFaultDrift) != 0) {
        EvaluateMotorFaults(false);  // still too far apart: raised again
    }
    // A refusal after a drift stop is only freed when the drift no longer exists.
    if ((mask & (kFaultObstruction | kFaultDrift)) != 0 && !(refused_by_drift_ && (active_faults_ & kFaultDrift) != 0)) {
        refused_ = 0;
    }
    return latched_faults_;
}

void DeskController::ReportFault(uint16_t fault_bit) {
    Raise(fault_bit);
    latched_faults_ = static_cast<uint16_t>(latched_faults_ | fault_bit);
    if ((fault_bit & kBlockingFaults) != 0) {
        BeginStop(false);
    }
}

// --- Faults ---------------------------------------------------------------------------------------------

void DeskController::Raise(uint16_t bit) {
    if ((active_faults_ & bit) != 0) {
        return;  // an active fault is reported once
    }
    active_faults_ = static_cast<uint16_t>(active_faults_ | bit);
    latched_faults_ = static_cast<uint16_t>(latched_faults_ | bit);
    uint16_t code = 0;
    for (uint32_t b = bit; b != 0; b >>= 1) {
        ++code;  // bit number + 1
    }
    last_fault_ = code;
    Push(bit == kFaultObstruction ? DeskEventType::kObstruction : DeskEventType::kFaultRaised, code);
}

void DeskController::Clear(uint16_t bit) {
    if ((active_faults_ & bit) == 0) {
        return;
    }
    active_faults_ = static_cast<uint16_t>(active_faults_ & ~bit);
    uint16_t code = 0;
    for (uint32_t b = bit; b != 0; b >>= 1) {
        ++code;
    }
    Push(DeskEventType::kFaultCleared, code);
}

void DeskController::EvaluateLin() {
    const lin::Phase phase = master_.CurrentPhase();
    if (phase == lin::Phase::kRetryWait) {
        startup_failed_ = true;
    } else if (phase == lin::Phase::kReleasing || phase == lin::Phase::kRunning) {
        startup_failed_ = false;
    }
    if (startup_failed_) {
        Raise(kFaultStartup);
        BeginStop(false);
    } else {
        Clear(kFaultStartup);
    }
    if (data_ok_) {
        data_was_good_ = true;
        Clear(kFaultLinLost);
    } else if (data_was_good_) {
        Raise(kFaultLinLost);
        BeginStop(false);
    }
}

// Motor error and drift, judged once per cycle from the motors whose answer is correct.
void DeskController::EvaluateMotorFaults(bool may_stop) {
    const lin::MotorStatus& left = master_.Motor(Side::kLeft);
    const lin::MotorStatus& right = master_.Motor(Side::kRight);
    const bool both = left.valid && right.valid;

    bool bad = false;
    for (const lin::MotorStatus* m : {&left, &right}) {
        bad = bad || (m->valid && (m->state == MotorState::kError || m->state == MotorState::kUnknown));
    }
    if (bad) {
        Raise(kFaultMotorError);
        if (may_stop) {
            BeginStop(false);
        }
    } else if (both) {
        Clear(kFaultMotorError);
    }

    if (!both) {
        return;
    }
    const int32_t drift = Drift();
    if (drift > config_.max_drift_raw) {
        const bool fresh = (active_faults_ & kFaultDrift) == 0;
        Raise(kFaultDrift);
        // A local motion that started with the fault active may level the desk, but not make it worse.
        // A stop by drift refuses that direction, like an obstruction: pressing on would add drift.
        if (may_stop && Moving() && (fresh || drift > drift_start_ + config_.drift_growth_raw)) {
            Refuse(true);
            BeginStop(false);
        }
    } else {
        Clear(kFaultDrift);
        ReleaseRefusal();
    }
}

bool DeskController::BlockedAt(size_t index) const {
    const lin::MotorStatus& m = master_.Motor(index == 0 ? Side::kLeft : Side::kRight);
    return m.valid && m.state == MotorState::kBlocked;
}

// Refuses the direction of the running motion, replacing an earlier refusal: with only one direction
// refused, the keys alone can always free a desk that is jammed both ways.
void DeskController::Refuse(bool drift) {
    refused_ = motion_ == MotionState::kMovingUp ? 1U : 2U;
    refused_by_drift_ = drift;
    moved_away_ = false;
}

// The refusal ends when the desk really moved the other way and, after a drift stop, the drift is gone.
void DeskController::ReleaseRefusal() {
    if (refused_ != 0 && moved_away_ && !(refused_by_drift_ && (active_faults_ & kFaultDrift) != 0)) {
        refused_ = 0;
        moved_away_ = false;
        Clear(kFaultObstruction);
    }
}

void DeskController::Obstruct() {
    Refuse(false);
    Raise(kFaultObstruction);
    BeginStop(false);  // no reversal: that needs a new key press
}

// Obstruction detection and its acknowledgement, once per cycle while a motion runs.
void DeskController::EvaluateMotion() {
    const uint32_t now = clock_.NowMs();
    const bool graced = Expired(now, motion_start_ + config_.start_grace_ms);
    for (size_t i = 0; i < 2; ++i) {
        if (!BlockedAt(i) && master_.Motor(i == 0 ? Side::kLeft : Side::kRight).valid) {
            blocked_stale_[i] = false;  // the old report is gone: a new one counts at once
        } else if (BlockedAt(i) && (!blocked_stale_[i] || graced)) {
            Obstruct();
            return;
        }
    }
    if (graced) {
        for (size_t i = 0; i < 2; ++i) {
            const lin::MotorStatus& m = master_.Motor(i == 0 ? Side::kLeft : Side::kRight);
            if (!m.valid) {
                continue;
            }
            const int32_t pos = m.position;
            if (!progress_armed_ || std::abs(pos - progress_ref_[i]) >= config_.progress_min_raw) {
                progress_ref_[i] = pos;
                progress_time_[i] = now;
            } else if (Expired(now, progress_time_[i] + config_.progress_timeout_ms)) {
                Obstruct();  // one stuck motor is enough, also while the other still moves
                return;
            }
        }
        progress_armed_ = true;
    }
    const bool up = motion_ == MotionState::kMovingUp;
    if (refused_ != 0 && refused_ != (up ? 1U : 2U)) {
        const int32_t mean = (MinRaw() + MaxRaw()) / 2;
        if ((up ? mean - ack_ref_ : ack_ref_ - mean) >= config_.progress_min_raw) {
            moved_away_ = true;
            ReleaseRefusal();
        }
    }
}

// --- State and events -----------------------------------------------------------------------------------

void DeskController::SetMotion(MotionState motion) {
    if (motion == motion_) {
        return;
    }
    motion_ = motion;
    if (motion == MotionState::kIdle) {
        source_ = Source::kNone;
    }
    Push(DeskEventType::kStateChanged);
}

void DeskController::Push(DeskEventType type, uint16_t code) {
    if (event_count_ == kEventCapacity) {  // full: drop the oldest
        event_head_ = (event_head_ + 1) % kEventCapacity;
        --event_count_;
    }
    DeskEvent event;
    event.type = type;
    event.fault_code = code;
    events_[(event_head_ + event_count_) % kEventCapacity] = event;
    ++event_count_;
}

bool DeskController::PopEvent(DeskEvent& out) {
    if (event_count_ == 0) {
        return false;
    }
    out = events_[event_head_];
    event_head_ = (event_head_ + 1) % kEventCapacity;
    --event_count_;
    return true;
}

Snapshot DeskController::GetSnapshot() const {
    Snapshot s;
    s.system = system_;
    s.motion = motion_;
    s.motion_source = source_;
    s.active_faults = active_faults_;
    s.latched_faults = latched_faults_;
    s.last_fault = last_fault_;
    s.local_override = local_override_;
    const bool valid = data_ok_ && LimitsValid();
    s.calibration = valid ? CalibrationState::kValid : CalibrationState::kUnknown;
    s.position_valid = valid;
    if (valid) {
        const int32_t lower = LowerRaw();
        // Mean of both motors for the display; the limit decisions use the extremes.
        const int32_t mean = (MinRaw() + MaxRaw()) / 2;
        s.position = std::max<int32_t>(0, ToTenthMm(mean - lower));
        s.target = s.position;
        s.upper_limit = ToTenthMm(UpperRaw() - lower);
        s.lower_limit_height = config_.height_at_raw_zero_0_1mm + ToTenthMm(lower);
        s.limit_flags = static_cast<uint8_t>((AtUpper() ? kLimitUpper : 0U) | (AtLower() ? kLimitLower : 0U));
    }
    return s;
}

}  // namespace bekantx::desk
