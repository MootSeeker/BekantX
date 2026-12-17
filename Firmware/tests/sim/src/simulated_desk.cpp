#include "sim/simulated_desk.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace bekantx::sim {
namespace {

using lin::MotorCommand;

// Written independently of core/lin: shared code would agree with itself even if it were wrong.
// Protected identifiers from the LIN identifier table.
struct KnownId {
    uint8_t id;
    uint8_t pid;
    bool master_writes;
    size_t size;
};
constexpr KnownId kKnownIds[] = {
    {lin::kNodeAux1, 0xC1, false, 0},
    {lin::kNodeMotorLeft, 0x08, false, 0},
    {lin::kNodeMotorRight, 0x49, false, 0},
    {lin::kNodeAux16, 0x50, false, 0},
    {lin::kNodeHeartbeat, 0x11, true, lin::kRuntimeSize},
    {lin::kNodeCommand, 0x92, true, lin::kRuntimeSize},
    {lin::kNodeDiagRequest, 0x3C, true, lin::kDiagSize},
    {lin::kNodeDiagAnswer, 0x7D, false, 0},
};

uint8_t PidOf(uint8_t id) {
    for (const KnownId& known : kKnownIds) {
        if (known.id == id) {
            return known.pid;
        }
    }
    std::abort();
}

uint8_t ChecksumOf(uint8_t id, const std::vector<uint8_t>& data) {
    const bool classic = id == lin::kNodeDiagRequest || id == lin::kNodeDiagAnswer;
    uint32_t sum = classic ? 0 : PidOf(id);
    for (const uint8_t byte : data) {
        sum += byte;
    }
    // Folding the carries in at the end is equal to adding them one by one.
    while (sum > 0xFF) {
        sum = (sum & 0xFF) + (sum >> 8);
    }
    return static_cast<uint8_t>(0xFF - sum);
}

// Duration at 19200 baud, rounded up: 14 bits break with delimiter, then 10 bits per byte.
uint32_t HeaderMs(size_t bytes_after_sync) {
    return static_cast<uint32_t>(((14 + 10 * (1 + bytes_after_sync)) * 1000 + 19199) / 19200);
}
uint32_t BytesMs(size_t bytes) { return static_cast<uint32_t>((10 * bytes * 1000 + 19199) / 19200); }

bool Reached(uint32_t now, uint32_t deadline) { return static_cast<int32_t>(now - deadline) >= 0; }

constexpr int64_t kMicro = 1000000;

}  // namespace

SimulatedDesk::SimulatedDesk(const port::IClock& clock, const SimConfig& config)
    : clock_(clock), config_(config), last_update_(clock.NowMs()) {
    for (Motor& motor : motors_) {
        motor.position_u = config_.start_position * kMicro;
    }
}

// --- Port -----------------------------------------------------------------------------------------

bool SimulatedDesk::Send(const uint8_t* data, size_t len) {
    Update();
    if (bus_.port_refuses) {
        return false;
    }
    const uint32_t now = clock_.NowMs();
    if (bus_busy_ && !Reached(now, bus_free_ms_)) {
        ++collisions_;
        bus_error_ = true;
    }
    answer_.clear();
    bus_busy_ = true;
    bus_free_ms_ = now + HeaderMs(len);
    if (bus_.dead || bus_.damaged_frames > 0) {
        if (!bus_.dead) {
            --bus_.damaged_frames;
        }
        bus_error_ = true;
        return true;
    }
    if (len == 0) {
        ++bad_frames_;
        return true;
    }
    for (const KnownId& known : kKnownIds) {
        if (known.pid != data[0]) {
            continue;
        }
        if (!known.master_writes && len == 1) {
            frames_.push_back({now, known.id, {}});
            PrepareAnswer(known.id);
            return true;
        }
        if (known.master_writes && len == known.size + 2) {
            const std::vector<uint8_t> payload(data + 1, data + 1 + known.size);
            if (data[len - 1] == ChecksumOf(known.id, payload)) {
                frames_.push_back({now, known.id, payload});
                HandleFrame(known.id, payload);
                return true;
            }
        }
    }
    ++bad_frames_;
    return true;
}

size_t SimulatedDesk::Receive(uint8_t* out, size_t max) {
    Update();
    if (answer_.empty() || !Reached(clock_.NowMs(), answer_ready_ms_)) {
        return 0;
    }
    const size_t count = std::min(max, answer_.size());
    std::copy_n(answer_.begin(), count, out);
    answer_.erase(answer_.begin(), answer_.begin() + static_cast<std::ptrdiff_t>(count));
    return count;
}

bool SimulatedDesk::TakeBusError() { return std::exchange(bus_error_, false); }

void SimulatedDesk::PrepareAnswer(uint8_t id) {
    if (id == lin::kNodeDiagAnswer) {
        if (std::exchange(diag_from_extra_, false)) {
            Answer(id, diag_answer_, extra_);
        } else if (diag_motor_) {
            Answer(id, diag_answer_, motors_[*diag_motor_]);
            diag_motor_.reset();
        }
        return;
    }
    if (!runtime_active_) {
        return;
    }
    for (const Motor& motor : motors_) {
        if (!motor.identifier || id != lin::kNodeMotorLeft + *motor.identifier) {
            continue;
        }
        const auto reported =
            static_cast<uint16_t>(std::clamp<int64_t>(motor.position_u / kMicro + motor.report_offset, 0, 0xFFFF));
        Answer(id, {static_cast<uint8_t>(reported & 0xFF), static_cast<uint8_t>(reported >> 8), RawState(motor)},
               motor);
    }
}

void SimulatedDesk::Answer(uint8_t id, std::vector<uint8_t> data, const Motor& motor) {
    if (motor.faults.absent || motor.faults.no_answer) {
        return;
    }
    if (bus_.dropped_answers > 0) {
        --bus_.dropped_answers;
        return;
    }
    uint8_t checksum = ChecksumOf(id, data);
    if (motor.faults.corrupt_checksum || bus_.corrupt_answers > 0) {
        checksum ^= 0x01;
        if (bus_.corrupt_answers > 0) {
            --bus_.corrupt_answers;
        }
    }
    data.push_back(checksum);
    answer_ready_ms_ = bus_free_ms_ + BytesMs(data.size()) - 1;  // both durations are rounded up
    bus_free_ms_ = answer_ready_ms_;
    answer_ = std::move(data);
}

uint8_t SimulatedDesk::RawState(const Motor& motor) const {
    if (motor.faults.raw_state) {
        return *motor.faults.raw_state;
    }
    if (motor.faults.error) {
        return lin::kRawStateError;
    }
    if (motor.faults.blocked) {
        return lin::kRawStateBlocked;
    }
    if (motor.limit_state != 0) {
        return motor.limit_state;
    }
    if (motor.calibrated_state) {
        return lin::kRawStateCalibrated;
    }
    switch (drive_) {
        case Drive::kCalibrate: return lin::kRawStateCalibrating;
        case Drive::kSlow: return motor.velocity_u != 0 ? lin::kRawStateMovingSlow : lin::kRawStateIdle;
        case Drive::kUp:
        case Drive::kDown: return lin::kRawStateMoving;
        case Drive::kHold: break;
    }
    return motor.velocity_u != 0 ? lin::kRawStateMoving : lin::kRawStateIdle;
}

// --- Frames ---------------------------------------------------------------------------------------

void SimulatedDesk::HandleFrame(uint8_t id, const std::vector<uint8_t>& data) {
    if (id == lin::kNodeDiagRequest) {
        HandleDiagnostic(data);
    } else if (id == lin::kNodeHeartbeat) {
        if (data != std::vector<uint8_t>{0, 0, 0}) {
            ++bad_frames_;
        }
    } else {
        HandleCommand(data[2], static_cast<uint16_t>(data[0] | (data[1] << 8)));
    }
}

std::optional<size_t> SimulatedDesk::MotorAt(uint8_t scan_address) const {
    for (size_t i = 0; i < motors_.size(); ++i) {
        if (config_.scan_address[i] == scan_address && !motors_[i].faults.absent) {
            return i;
        }
    }
    return std::nullopt;
}

uint8_t SimulatedDesk::AssignedCount() const {
    return static_cast<uint8_t>((motors_[0].identifier ? 1 : 0) + (motors_[1].identifier ? 1 : 0));
}

void SimulatedDesk::HandleDiagnostic(const std::vector<uint8_t>& d) {
    diag_motor_.reset();
    diag_from_extra_ = false;
    const uint8_t assigned = AssignedCount();
    const uint8_t found = assigned > 0 ? 0x00 : 0xFF;
    const uint8_t identifier = assigned == 0 ? 0x07 : static_cast<uint8_t>(assigned - 1);
    const std::vector<uint8_t> announce{0xFF, 0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const std::vector<uint8_t> prepare1{0xFF, 0x01, 0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const std::vector<uint8_t> prepare2{0xD0, 0x02, 0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const std::vector<uint8_t> finish1{0xD0, 0x01, 0x07, found, 0xFF, 0xFF, 0xFF, 0xFF};
    const std::vector<uint8_t> finish2{0xD0, 0x02, 0x07, found, 0xFF, 0xFF, 0xFF, 0xFF};

    if (d == announce) {
        // Starts a new discovery from any state, also after a reset of the controller alone.
        if (runtime_active_ || prepared1_) {
            announcements_ = 0;
        }
        runtime_active_ = prepared1_ = prepared2_ = finished1_ = false;
        for (Motor& motor : motors_) {
            motor.identifier.reset();
        }
        drive_ = Drive::kHold;
        ++announcements_;
        return;
    }
    if (d == prepare1 && announcements_ >= 2) {
        prepared1_ = true;
        return;
    }
    // Same bytes as finish2 while no motor is assigned, hence first.
    if (d == prepare2 && prepared1_ && !prepared2_) {
        prepared2_ = true;
        return;
    }
    if (d == finish1 && prepared2_) {
        finished1_ = true;
        return;
    }
    if (d == finish2 && finished1_) {
        runtime_active_ = assigned > 0;
        return;
    }

    const bool fill_ok = std::all_of(d.begin() + 4, d.end(), [](uint8_t b) { return b == 0xFF; });
    const std::optional<size_t> motor = MotorAt(d[0]);
    if (!prepared2_ || d[0] >= lin::kScanNodes || !fill_ok) {
        ++bad_frames_;
        return;
    }
    std::vector<uint8_t> answer{d[0], 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    switch (d[1]) {
        case lin::kOpScan:
            if (d[2] != identifier || d[3] != found) {
                ++bad_frames_;
                return;
            }
            diag_from_extra_ = !motor && config_.extra_node == d[0];
            break;
        case lin::kOpReadRegister: {
            if (d[3] != 0 || !motor) {
                ++bad_frames_;
                return;
            }
            const uint16_t lower = config_.lower_limit[*motor];
            const uint16_t upper = config_.upper_limit[*motor];
            answer[0] = d[2];
            switch (d[2]) {
                case lin::kRegProperty: answer[1] = config_.property; break;
                case lin::kRegLowerHigh: answer[1] = static_cast<uint8_t>(lower >> 8); break;
                case lin::kRegLowerLow: answer[1] = static_cast<uint8_t>(lower & 0xFF); break;
                case lin::kRegUpperHigh: answer[1] = static_cast<uint8_t>(upper >> 8); break;
                case lin::kRegUpperLow: answer[1] = static_cast<uint8_t>(upper & 0xFF); break;
                default: ++bad_frames_; return;
            }
            break;
        }
        case lin::kOpWriteIdentifier: {
            // A repetition after a lost acknowledge carries the identifier the motor already has.
            const bool repeated = motor && motors_[*motor].identifier == d[2];
            if (d[3] != 0 || !motor || (!repeated && d[2] != assigned)) {
                ++bad_frames_;
                return;
            }
            motors_[*motor].identifier = d[2];
            answer[0] = lin::kIdentifierAck;
            break;
        }
        default: ++bad_frames_; return;
    }
    if (motor && d[1] != lin::kOpScan && bus_.wrong_echoes > 0) {
        --bus_.wrong_echoes;
        answer[0] ^= 0x01;
    }
    if (motor || diag_from_extra_) {
        diag_motor_ = motor;
        diag_answer_ = std::move(answer);
    }
}

void SimulatedDesk::HandleCommand(uint8_t raw, uint16_t position) {
    if (!runtime_active_) {
        ++bad_frames_;
        return;
    }
    const uint32_t now = clock_.NowMs();
    const auto command = static_cast<MotorCommand>(raw);
    commands_.push_back({now, command, position});
    last_command_ms_ = now;

    Drive wanted = Drive::kHold;
    switch (command) {
        case MotorCommand::kUp: wanted = Drive::kUp; break;
        case MotorCommand::kDown: wanted = Drive::kDown; break;
        case MotorCommand::kSlow:
            wanted = Drive::kSlow;
            slow_target_ = position;
            break;
        case MotorCommand::kCalibrate: wanted = Drive::kCalibrate; break;
        case MotorCommand::kAnnounce: announced_ = true; break;
        case MotorCommand::kCalibrateEnd:
            for (Motor& motor : motors_) {
                if (motor.calibrated_state) {
                    motor.calibrated_state = false;
                    motor.report_offset = 0;
                }
            }
            break;
        case MotorCommand::kReleaseLimitA:
        case MotorCommand::kReleaseLimitB: HandleRelease(command); break;
        case MotorCommand::kIdle:
        case MotorCommand::kStop: break;
        case MotorCommand::kLimitStart:
        case MotorCommand::kLimitHigh:
        case MotorCommand::kLimitLow: break;  // purpose unclear, modelled as "no movement"
        default: ++bad_frames_; break;
    }
    if (wanted != Drive::kHold && config_.require_announcement && !announced_) {
        ++unannounced_;
        wanted = Drive::kHold;
    }
    if (wanted == Drive::kHold && command != MotorCommand::kAnnounce) {
        announced_ = false;
    }
    if (wanted != Drive::kHold && wanted != drive_) {
        for (Motor& motor : motors_) {
            motor.calibrated_state = false;
        }
    }
    drive_ = wanted;
}

void SimulatedDesk::HandleRelease(MotorCommand command) {
    const uint8_t released =
        command == MotorCommand::kReleaseLimitA ? lin::kRawStateLimitA : lin::kRawStateLimitB;
    for (Motor& motor : motors_) {
        if (motor.limit_state == released && ++motor.releases >= config_.release_cycles) {
            motor.limit_state = 0;
        }
    }
}

// --- Mechanics ------------------------------------------------------------------------------------

void SimulatedDesk::Update() {
    const uint32_t now = clock_.NowMs();
    while (last_update_ != now) {
        ++last_update_;
        StepMillisecond();
    }
}

void SimulatedDesk::StepMillisecond() {
    if (drive_ != Drive::kHold && config_.on_command_loss == CommandLoss::kStopsAfterCycles &&
        last_update_ - last_command_ms_ > config_.loss_cycles * config_.cycle_ms) {
        drive_ = Drive::kHold;
        announced_ = false;
    }
    for (size_t i = 0; i < motors_.size(); ++i) {
        StepMotor(i);
    }
}

void SimulatedDesk::StepMotor(size_t index) {
    Motor& motor = motors_[index];
    if (motor.faults.blocked || motor.faults.error || motor.faults.absent || motor.faults.stuck) {
        motor.velocity_u = 0;
        return;
    }
    // Raw steps per second, times 1000 = millionths of a step per millisecond.
    int64_t wanted = 0;
    const int64_t target_u = (static_cast<int64_t>(slow_target_) - motor.report_offset) * kMicro;
    const int64_t end_low_u = config_.end_stop_low * kMicro;
    const int64_t end_high_u = config_.end_stop_high * kMicro;
    switch (drive_) {
        case Drive::kHold: break;
        case Drive::kUp: wanted = config_.speed; break;
        case Drive::kDown: wanted = -config_.speed; break;
        case Drive::kSlow:
            if (motor.position_u != target_u) {
                wanted = motor.position_u < target_u ? config_.slow_speed : -config_.slow_speed;
            }
            break;
        case Drive::kCalibrate: wanted = motor.calibrated_state ? 0 : -config_.calibration_speed; break;
    }
    wanted = wanted * 1000 * motor.faults.speed_percent / 100;

    const int64_t step = config_.acceleration;  // raw/s^2 equals millionths of a step per ms^2
    if (motor.velocity_u < wanted) {
        motor.velocity_u = std::min(wanted, motor.velocity_u + step);
    } else {
        motor.velocity_u = std::max(wanted, motor.velocity_u - step);
    }
    const int64_t before = motor.position_u;
    motor.position_u += motor.velocity_u;

    const bool passed = before < target_u ? motor.position_u >= target_u : motor.position_u <= target_u;
    if (drive_ == Drive::kSlow && before != target_u && passed) {
        motor.position_u = target_u;
        motor.velocity_u = 0;
    }
    if (drive_ == Drive::kCalibrate && motor.position_u <= config_.lower_limit[index] * kMicro) {
        motor.calibrated_state = true;
        motor.velocity_u = 0;
    }
    if (motor.position_u <= end_low_u || motor.position_u >= end_high_u) {
        motor.position_u = std::clamp(motor.position_u, end_low_u, end_high_u);
        motor.velocity_u = 0;
        if (before != motor.position_u) {
            hit_end_stop_ = true;
        }
    }
}

// --- Test access ----------------------------------------------------------------------------------

void SimulatedDesk::LosePosition(lin::Side side, uint16_t reported) {
    Motor& motor = motors_[Index(side)];
    motor.report_offset = reported - Position(side);
}

void SimulatedDesk::SetLimitState(lin::Side side, uint8_t raw_state) {
    motors_[Index(side)].limit_state = raw_state;
    motors_[Index(side)].releases = 0;
}

void SimulatedDesk::PowerCycle() {
    Update();
    for (Motor& motor : motors_) {
        motor.identifier.reset();
        motor.calibrated_state = false;
        motor.velocity_u = 0;
    }
    announcements_ = 0;
    runtime_active_ = prepared1_ = prepared2_ = finished1_ = announced_ = false;
    drive_ = Drive::kHold;
    diag_motor_.reset();
    answer_.clear();
}

int32_t SimulatedDesk::Position(lin::Side side) {
    Update();
    return static_cast<int32_t>(motors_[Index(side)].position_u / kMicro);
}

void SimulatedDesk::SetPosition(lin::Side side, int32_t position) {
    Update();
    motors_[Index(side)].position_u = position * kMicro;
    motors_[Index(side)].velocity_u = 0;
}

bool SimulatedDesk::Moving() {
    Update();
    return motors_[0].velocity_u != 0 || motors_[1].velocity_u != 0;
}

void SimulatedDesk::ClearRecords() {
    frames_.clear();
    commands_.clear();
}

}  // namespace bekantx::sim
