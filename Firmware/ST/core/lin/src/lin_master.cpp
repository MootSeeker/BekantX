#include "lin/lin_master.hpp"

#include <limits>

namespace bekantx::lin {
namespace {

// A runtime read takes 3.9 ms at 19200 baud; a shorter slot would cut off the answer.
constexpr uint32_t kMinSlotMs = 4;
constexpr uint8_t kMaxRetries = 2;  // repetitions of one diagnostic exchange before the attempt fails

constexpr uint8_t kReadSlot = kRequestToReadSlots;
constexpr uint8_t kAnswerSlot = kReadSlot + kReadToAnswerSlots;
constexpr uint8_t kExchangeSlots = kAnswerSlot + kAnswerToRequestSlots;

constexpr std::array<uint8_t, kRegisterCount> kRegisterOrder = {
    kRegProperty, kRegLowerHigh, kRegLowerLow, kRegUpperHigh, kRegUpperLow};

constexpr uint16_t Word(uint8_t high, uint8_t low) {
    return static_cast<uint16_t>((static_cast<uint32_t>(high) << 8U) | low);
}

bool IsCommandFrame(const Frame& frame) { return frame.bytes[0] == ProtectedId(kNodeCommand); }

}  // namespace

LinMaster::LinMaster(port::ILinPort& port, port::IClock& clock, const desk::DeskConfig& config)
    : port_(port),
      clock_(clock),
      slot_ms_(config.lin_slot_ms < kMinSlotMs ? kMinSlotMs : config.lin_slot_ms),
      slots_per_cycle_(config.lin_slots_per_cycle < kMinSlotsPerCycle ? kMinSlotsPerCycle
                                                                       : config.lin_slots_per_cycle),
      retry_ms_(config.startup_retry_ms) {}

void LinMaster::Tick() {
    const uint32_t now = clock_.NowMs();
    if (started_ && now - slot_start_ < slot_ms_) {
        if (send_pending_) {
            if (IsCommandFrame(pending_)) {
                SendCommandFrame();  // a stop set while the port was busy must not wait a whole cycle
            }
            TrySend(now);
        }
        return;
    }
    const bool refused = send_pending_;
    if (refused) {
        ++refused_frames_;
        send_pending_ = false;
    }
    const bool bus_error = port_.TakeBusError();
    if (bus_error) {
        ++bus_errors_;
    }
    // Anchored to now, not to the planned time: after a late call the next frame still gets a full slot.
    started_ = true;
    slot_start_ = now;

    const bool failed = refused || bus_error;
    if (phase_ == Phase::kReleasing || phase_ == Phase::kRunning) {
        RunRuntimeSlot(failed);
    } else {
        if (++slot_ >= slots_per_cycle_) {
            slot_ = 0;
            ++completed_cycles_;
        }
        if (phase_ == Phase::kStartup) {
            RunStartupSlot(failed, now);
        } else if (now - wait_start_ >= retry_ms_) {
            BeginStartup();
        }
    }
    if (send_pending_) {
        TrySend(now);
    }
}

bool LinMaster::SetCommand(MotorCommand command, uint16_t position) {
    if (phase_ != Phase::kReleasing && phase_ != Phase::kRunning) {
        return false;
    }
    user_command_ = true;
    command_ = command;
    command_position_ = position;
    return true;
}

void LinMaster::SetIdle() { user_command_ = false; }

void LinMaster::Restart() { BeginStartup(); }

// --- Startup --------------------------------------------------------------------------------------

void LinMaster::BeginStartup() {
    phase_ = Phase::kStartup;  // slot_ goes on, so the cycle counter sees no gap
    send_pending_ = false;
    user_command_ = false;
    motors_ = {};
    limits_ = {};
    announcements_ = 0;
    scan_node_ = 0;
    found_ = 0;
    GoTo(Step::kAnnounce);
}

void LinMaster::GoTo(Step step) {
    step_ = step;
    exchange_slot_ = 0;
    exchange_failed_ = false;
    retries_ = 0;
}

void LinMaster::FailStartup(StartupError error, uint32_t now) {
    phase_ = Phase::kRetryWait;
    wait_start_ = now;
    startup_error_ = error;
    ++startup_failures_;
}

void LinMaster::Retry(uint32_t now) {
    if (retries_ >= kMaxRetries) {
        FailStartup(StartupError::kBadAnswer, now);
        return;
    }
    ++retries_;
}

void LinMaster::RunStartupSlot(bool failed, uint32_t now) {
    // Slot 0 follows the pause of the previous exchange, so an error seen there is not ours.
    exchange_failed_ = exchange_slot_ != 0 && (exchange_failed_ || failed);
    const uint8_t slot = exchange_slot_;
    exchange_slot_ = static_cast<uint8_t>((slot + 1) % kExchangeSlots);
    if (slot == 0) {
        SendStartupRequest();
    } else if (slot == kReadSlot) {
        Queue(BuildRead(kNodeDiagAnswer));
    } else if (slot == kAnswerSlot) {
        // Moving on to another step must keep the pause before the next request.
        HandleStartupAnswer(now);
        exchange_slot_ = kAnswerSlot + 1;
    }
}

void LinMaster::SendStartupRequest() {
    const uint8_t node_found = found_ > 0 ? kNodeFoundYes : kNodeFoundNo;
    // Nodes are probed with 0x07 until the first is found, afterwards with the identifier given last.
    const auto scan_identifier = found_ == 0 ? kStartupIdentifier : static_cast<uint8_t>(found_ - 1);
    uint8_t d[kDiagSize] = {kFill, kFill, kFill, kFill, kFill, kFill, kFill, kFill};
    switch (step_) {
        case Step::kAnnounce:
            d[0] = kBroadcast;
            d[1] = kStartupIdentifier;
            break;
        case Step::kPrepare1:
            d[0] = kBroadcast;
            d[1] = 0x01;
            d[2] = kStartupIdentifier;
            break;
        case Step::kPrepare2:
            d[0] = kGroup;
            d[1] = 0x02;
            d[2] = kStartupIdentifier;
            break;
        case Step::kScan:
            d[0] = scan_node_;
            d[1] = kOpScan;
            d[2] = scan_identifier;
            d[3] = node_found;
            break;
        case Step::kReadRegister:
            d[0] = scan_node_;
            d[1] = kOpReadRegister;
            d[2] = kRegisterOrder[register_index_];
            d[3] = 0;
            break;
        case Step::kWriteIdentifier:
            d[0] = scan_node_;
            d[1] = kOpWriteIdentifier;
            d[2] = scan_identifier;  // found_ already counts this node: 0 for the first, 1 for the second
            d[3] = 0;
            break;
        case Step::kFinish1:
        case Step::kFinish2:
            d[0] = kGroup;
            d[1] = step_ == Step::kFinish1 ? 0x01 : 0x02;
            d[2] = kStartupIdentifier;
            d[3] = node_found;
            break;
    }
    Queue(BuildWrite(kNodeDiagRequest, d, kDiagSize));
}

void LinMaster::HandleStartupAnswer(uint32_t now) {
    uint8_t data[kDiagSize] = {};
    ParseResult result = ReadAnswer(kNodeDiagAnswer, data, kDiagSize);
    if (exchange_failed_) {
        result = ParseResult::kBadChecksum;  // a damaged exchange is neither an answer nor a silent node
    }
    const bool ok = result == ParseResult::kOk;
    // Announcement, preparation and finish frames address both motors at once. What comes back is
    // unknown and may collide, so nothing is concluded from it. If one got lost, the scan finds nothing.
    switch (step_) {
        case Step::kAnnounce:
            if (++announcements_ >= kAnnouncements) {
                GoTo(Step::kPrepare1);
            }
            break;
        case Step::kPrepare1: GoTo(Step::kPrepare2); break;
        case Step::kPrepare2: GoTo(Step::kScan); break;
        case Step::kScan: HandleScanAnswer(result, now); break;
        case Step::kReadRegister: HandleRegisterAnswer(ok, data, now); break;
        case Step::kWriteIdentifier: HandleIdentifierAnswer(ok, data, now); break;
        case Step::kFinish1: GoTo(Step::kFinish2); break;
        case Step::kFinish2: FinishStartup(now); break;
    }
}

void LinMaster::HandleScanAnswer(ParseResult result, uint32_t now) {
    if (result == ParseResult::kNoAnswer) {
        NextScanNode();
    } else if (result != ParseResult::kOk) {
        Retry(now);
    } else if (found_ >= kMotorCount) {
        FailStartup(StartupError::kExtraNode, now);
    } else {
        ++found_;
        register_index_ = 0;
        GoTo(Step::kReadRegister);
    }
}

void LinMaster::NextScanNode() {
    ++scan_node_;
    GoTo(scan_node_ < kScanNodes ? Step::kScan : Step::kFinish1);
}

void LinMaster::HandleRegisterAnswer(bool ok, const uint8_t (&data)[kDiagSize], uint32_t now) {
    // The echoed register number guards against taking a late answer for this one.
    if (!ok || data[0] != kRegisterOrder[register_index_]) {
        Retry(now);
        return;
    }
    registers_[register_index_] = data[1];
    ++register_index_;
    if (register_index_ < kRegisterCount) {
        GoTo(Step::kReadRegister);
        return;
    }
    MotorLimits& limits = limits_[found_ - 1U];
    limits.property = registers_[0];
    limits.lower = Word(registers_[1], registers_[2]);
    limits.upper = Word(registers_[3], registers_[4]);
    limits.valid = limits.lower < limits.upper;
    GoTo(Step::kWriteIdentifier);
}

void LinMaster::HandleIdentifierAnswer(bool ok, const uint8_t (&data)[kDiagSize], uint32_t now) {
    if (!ok || data[0] != kIdentifierAck) {
        Retry(now);
        return;
    }
    NextScanNode();
}

void LinMaster::FinishStartup(uint32_t now) {
    if (found_ < kMotorCount) {
        FailStartup(found_ == 0 ? StartupError::kNoMotor : StartupError::kOneMotor, now);
        return;
    }
    startup_error_ = StartupError::kNone;
    phase_ = Phase::kReleasing;
    slot_ = 0;
}

// --- Runtime --------------------------------------------------------------------------------------

void LinMaster::RunRuntimeSlot(bool failed) {
    const uint8_t slot = slot_;
    slot_ = static_cast<uint8_t>((slot + 1U) % slots_per_cycle_);

    // First the result of the previous slot, `failed` belongs to its frame.
    if (slot == kSlotReadLeft + 1) {
        EvaluateMotor(Side::kLeft, failed);
    } else if (slot == kSlotReadRight + 1) {
        EvaluateMotor(Side::kRight, failed);
        UpdateRelease();
        ++motor_data_count_;
    } else if (slot == kSlotAfterCommand && !failed) {
        ++last_sent_.count;
        last_sent_.command = in_flight_command_;
        last_sent_.position = in_flight_position_;
    }

    if (slot == kSlotHeartbeat) {
        constexpr uint8_t kZeros[kRuntimeSize] = {};
        Queue(BuildWrite(kNodeHeartbeat, kZeros, kRuntimeSize));
    } else if (slot == kSlotReadLeft) {
        Queue(BuildRead(kNodeMotorLeft));
    } else if (slot == kSlotReadRight) {
        Queue(BuildRead(kNodeMotorRight));
    } else if (slot >= kSlotAux16First && slot <= kSlotAux16Last) {
        Queue(BuildRead(kNodeAux16));
    } else if (slot == kSlotAux1) {
        Queue(BuildRead(kNodeAux1));
    } else if (slot == kSlotCommand) {
        SendCommandFrame();
    }
}

void LinMaster::EvaluateMotor(Side side, bool failed) {
    MotorStatus& motor = motors_[static_cast<size_t>(side)];
    uint8_t data[kRuntimeSize] = {};
    const uint8_t node = side == Side::kLeft ? kNodeMotorLeft : kNodeMotorRight;
    const ParseResult result = ReadAnswer(node, data, kRuntimeSize);
    if (failed || result != ParseResult::kOk) {
        motor.valid = false;
        if (motor.missed < std::numeric_limits<uint8_t>::max()) {
            ++motor.missed;
        }
        return;
    }
    motor.position = Word(data[1], data[0]);
    motor.raw_state = data[2];
    motor.state = DecodeMotorState(data[2]);
    motor.valid = true;
    motor.has_data = true;
    motor.missed = 0;
}

void LinMaster::UpdateRelease() {
    if (phase_ != Phase::kReleasing) {
        return;
    }
    for (const MotorStatus& motor : motors_) {
        if (!motor.valid || motor.state == MotorState::kLimitA || motor.state == MotorState::kLimitB) {
            return;
        }
    }
    phase_ = Phase::kRunning;
}

uint16_t LinMaster::ReferencePosition() const {
    const MotorStatus& left = motors_[0];
    const MotorStatus& right = motors_[1];
    if (left.has_data && right.has_data) {
        return left.position < right.position ? left.position : right.position;
    }
    return left.has_data ? left.position : right.position;  // 0 while neither has answered
}

void LinMaster::SendCommandFrame() {
    MotorCommand command = MotorCommand::kIdle;
    uint16_t position = ReferencePosition();
    if (user_command_) {
        command = command_;
        position = command_position_;
    } else if (phase_ == Phase::kReleasing) {
        const bool limit_a = motors_[0].state == MotorState::kLimitA || motors_[1].state == MotorState::kLimitA;
        const bool limit_b = motors_[0].state == MotorState::kLimitB || motors_[1].state == MotorState::kLimitB;
        if (limit_a || limit_b) {
            command = limit_a ? MotorCommand::kReleaseLimitA : MotorCommand::kReleaseLimitB;
            position = kReleasePosition;
        }
    }
    const uint8_t data[kRuntimeSize] = {static_cast<uint8_t>(position & 0xFFU), static_cast<uint8_t>(position >> 8U),
                                        static_cast<uint8_t>(command)};
    in_flight_command_ = command;
    in_flight_position_ = position;
    Queue(BuildWrite(kNodeCommand, data, kRuntimeSize));
}

// --- Port access ----------------------------------------------------------------------------------

void LinMaster::Queue(const Frame& frame) {
    pending_ = frame;
    send_pending_ = true;
}

void LinMaster::TrySend(uint32_t now) {
    if (!port_.Send(pending_.bytes.data(), pending_.size)) {
        return;
    }
    send_pending_ = false;
    slot_start_ = now;  // a frame that had to wait still gets its full slot
    if (IsCommandFrame(pending_)) {
        ++completed_cycles_;
    }
}

ParseResult LinMaster::ReadAnswer(uint8_t id, uint8_t* out, size_t expected) {
    uint8_t raw[kMaxFrame] = {};  // one byte more than the longest answer, so an overlong one is noticed
    const size_t received = port_.Receive(raw, sizeof(raw));
    return ParseAnswer(id, raw, received, out, expected);
}

}  // namespace bekantx::lin
