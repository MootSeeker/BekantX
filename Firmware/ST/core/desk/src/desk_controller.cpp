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

    if (Moving() && !data_ok_) {
        BeginStop(false);  // the motion is dropped for good; kStopping ends only with data again
        return;
    }
    if (motion_ == MotionState::kStopping) {
        // Anything but a moving state counts as standstill here; judging faulty states is the next step.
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
        // Data lost shows as kStartup until the next step maps it to a fault.
        if (master_.CurrentPhase() != lin::Phase::kRunning || !data_ok_) {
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
    latched_faults_ = static_cast<uint16_t>(latched_faults_ & ~mask);
    return latched_faults_;
}

void DeskController::ReportFault(uint16_t fault_bit) {
    latched_faults_ = static_cast<uint16_t>(latched_faults_ | fault_bit);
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

void DeskController::Push(DeskEventType type) {
    if (event_count_ == kEventCapacity) {  // full: drop the oldest
        event_head_ = (event_head_ + 1) % kEventCapacity;
        --event_count_;
    }
    DeskEvent event;
    event.type = type;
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
    s.latched_faults = latched_faults_;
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
