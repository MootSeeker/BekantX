// Non-blocking LIN master for the desk: startup/discovery, then the cyclic runtime schedule.
//
// It only transports: it neither judges motor data nor decides about motion. The motion controller
// on top owns it and, on every tick, does this:
//   1. SetCommand() / SetIdle() for decisions that depend on time (hold expired, stop requested)
//   2. Tick()
//   3. if MotorDataCount() changed: evaluate Motor(..) and set the command. There are seven slots
//      between fresh motor data and the command frame of the same cycle.
// The command frame always carries the command that is set when its slot begins, so a stop replaces
// a motion command up to that instant and leaves with the next command frame.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "bekantx/config.hpp"
#include "bekantx/ports.hpp"
#include "lin/bekant_protocol.hpp"
#include "lin/lin_frame.hpp"

namespace bekantx::lin {

enum class Phase : uint8_t {
    kStartup,     // discovery running, no motor data
    kRetryWait,   // discovery failed, next attempt after startup_retry_ms
    kReleasing,   // runtime cycle, but a motor still reports 0xA5/0x25 or has not answered yet
    kRunning,     // runtime cycle, both motors answered since startup
};

enum class StartupError : uint8_t {
    kNone,
    kNoMotor,      // no node answered the scan
    kOneMotor,     // the desk has two; running it with one would tilt it
    kExtraNode,    // more than two: unclear which are the motors, so their limits would be a guess
    kBadAnswer,    // an answer stayed missing, damaged or unexpected after all retries
};

struct MotorStatus {
    uint16_t position = 0;                      // last correct answer, raw steps
    uint8_t raw_state = 0;                      // last correct answer; meaningless until has_data
    MotorState state = MotorState::kUnknown;    // decoded raw_state, kUnknown until has_data
    bool valid = false;                         // the answer of the latest cycle was correct
    bool has_data = false;                      // at least one correct answer since startup
    uint8_t missed = 0;                         // cycles in a row without a correct answer, saturates
};

struct MotorLimits {
    uint16_t lower = 0;
    uint16_t upper = 0;
    uint8_t property = 0;   // register 0x09, meaning unknown
    bool valid = false;     // read completely and lower < upper
};

// The latest command frame that left without a bus error. `count` tells repeated frames apart.
struct SentCommand {
    uint32_t count = 0;
    MotorCommand command = MotorCommand::kIdle;
    uint16_t position = 0;
};

class LinMaster final {
public:
    LinMaster(port::ILinPort& port, port::IClock& clock, const desk::DeskConfig& config);

    // Call at least once per millisecond. At most one frame is sent per slot. A late call runs the
    // slot that is due and stretches the cycle: nothing is skipped and nothing is caught up.
    void Tick();

    // Command for every following cycle until changed. Refused (false) in kStartup and kRetryWait:
    // a command from before a restart must never move the desk afterwards.
    bool SetCommand(MotorCommand command, uint16_t position);
    // Back to the automatic command: idle (0xFC) at the current position, or in kReleasing the
    // special response to the motor state.
    void SetIdle();
    // Drops the command and all motor data and runs the discovery again.
    void Restart();

    Phase CurrentPhase() const { return phase_; }
    const MotorStatus& Motor(Side side) const { return motors_[static_cast<size_t>(side)]; }
    const MotorLimits& Limits(Side side) const { return limits_[static_cast<size_t>(side)]; }
    // Increases once per runtime cycle after both motor answers were evaluated, missing ones included.
    uint32_t MotorDataCount() const { return motor_data_count_; }
    const SentCommand& LastSent() const { return last_sent_; }

    // Increases once per cycle while the schedule runs. It stops in the runtime phases if the port
    // no longer accepts the command frame. Bus errors do not stop it: a reset would not cure them.
    uint32_t CompletedCycles() const { return completed_cycles_; }
    uint32_t BusErrors() const { return bus_errors_; }            // slots with an error reported by the port
    uint32_t RefusedFrames() const { return refused_frames_; }    // frames the port refused for a whole slot
    uint32_t StartupFailures() const { return startup_failures_; }
    StartupError LastStartupError() const { return startup_error_; }

private:
    enum class Step : uint8_t {
        kAnnounce, kPrepare1, kPrepare2, kScan, kReadRegister, kWriteIdentifier, kFinish1, kFinish2,
    };

    void BeginStartup();
    void FailStartup(StartupError error, uint32_t now);
    void RunStartupSlot(bool failed, uint32_t now);
    void SendStartupRequest();
    void HandleStartupAnswer(uint32_t now);
    void HandleScanAnswer(ParseResult result, uint32_t now);
    void HandleRegisterAnswer(bool ok, const uint8_t (&data)[kDiagSize], uint32_t now);
    void HandleIdentifierAnswer(bool ok, const uint8_t (&data)[kDiagSize], uint32_t now);
    void FinishStartup(uint32_t now);
    void NextScanNode();
    void Retry(uint32_t now);
    void GoTo(Step step);

    void RunRuntimeSlot(bool failed);
    void EvaluateMotor(Side side, bool failed);
    void UpdateRelease();
    void SendCommandFrame();
    uint16_t ReferencePosition() const;

    void Queue(const Frame& frame);
    void TrySend(uint32_t now);
    ParseResult ReadAnswer(uint8_t id, uint8_t* out, size_t expected);

    port::ILinPort& port_;
    port::IClock& clock_;
    const uint32_t slot_ms_;
    const uint8_t slots_per_cycle_;
    const uint32_t retry_ms_;

    // Slot engine
    bool started_ = false;
    uint32_t slot_start_ = 0;
    uint8_t slot_ = 0;             // runtime: slot of the cycle; otherwise only counts cycles
    Frame pending_{};
    bool send_pending_ = false;

    // Startup
    Phase phase_ = Phase::kStartup;
    Step step_ = Step::kAnnounce;
    uint8_t exchange_slot_ = 0;
    bool exchange_failed_ = false;
    uint8_t announcements_ = 0;
    uint8_t scan_node_ = 0;
    uint8_t found_ = 0;
    uint8_t register_index_ = 0;
    uint8_t retries_ = 0;
    std::array<uint8_t, kRegisterCount> registers_{};
    uint32_t wait_start_ = 0;
    uint32_t startup_failures_ = 0;
    StartupError startup_error_ = StartupError::kNone;

    // Runtime
    std::array<MotorStatus, kMotorCount> motors_{};
    std::array<MotorLimits, kMotorCount> limits_{};
    bool user_command_ = false;
    MotorCommand command_ = MotorCommand::kIdle;
    uint16_t command_position_ = 0;
    SentCommand last_sent_{};
    MotorCommand in_flight_command_ = MotorCommand::kIdle;
    uint16_t in_flight_position_ = 0;

    uint32_t motor_data_count_ = 0;
    uint32_t completed_cycles_ = 0;
    uint32_t bus_errors_ = 0;
    uint32_t refused_frames_ = 0;
};

}  // namespace bekantx::lin
