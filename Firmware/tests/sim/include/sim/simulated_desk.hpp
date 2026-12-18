// A desk on the other end of port::ILinPort, for host tests.
//
// It models our UNDERSTANDING of the desk (Docs/bekant-lin-protocol.md), not the desk. Everything
// the document leaves open is either a switch or marked "model choice" here. A green test against
// this class says nothing about the real mechanics.
//
// Two physical motors sit at scan addresses. The first one found gets identifier 0 and answers at
// runtime node 8 (left), the second gets identifier 1 and answers at node 9 (right). Keep
// scan_address[0] < scan_address[1], otherwise Side::kLeft below names the motor at node 9.
//
// Time comes from the clock alone; the desk catches up on every call, so no tick function is needed.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "bekantx/ports.hpp"
#include "lin/bekant_protocol.hpp"

namespace bekantx::sim {

// What the desk does when command frames stop arriving during a motion: unknown in reality.
enum class CommandLoss : uint8_t { kStopsAfterCycles, kKeepsMoving };

struct SimConfig {
    std::array<uint8_t, 2> scan_address = {2, 5};  // model choice: not 0, so the scan has to search
    std::optional<uint8_t> extra_node;             // an unknown third node that answers the scan
    std::array<uint16_t, 2> lower_limit = {162, 162};   // reported in the limit registers
    std::array<uint16_t, 2> upper_limit = {6537, 6537};
    uint8_t property = 0x11;                // register 0x09, meaning unknown
    uint16_t start_position = 2000;
    // Mechanical end stops. Reaching one while driven sets HitEndStop(): a controller never should.
    int32_t end_stop_low = 100;
    int32_t end_stop_high = 6600;

    // Dynamics, model choice: 38 mm/s at 10 steps per millimetre.
    int32_t speed = 380;                    // raw steps per second
    int32_t slow_speed = 200;
    int32_t acceleration = 1500;            // raw steps per second^2, also the braking
    int32_t calibration_speed = 200;        // down to the lower limit, which is the reference

    CommandLoss on_command_loss = CommandLoss::kStopsAfterCycles;
    uint32_t loss_cycles = 3;
    uint32_t cycle_ms = 100;                // only used to turn loss_cycles into a time

    // Ignore motion commands that were not announced with 0xC4 since the desk last stood still.
    bool require_announcement = true;
    uint32_t release_cycles = 3;            // release commands needed to leave 0xA5 / 0x25
};

// Faults of one motor, free to change at any time.
struct MotorFaults {
    bool absent = false;             // not found at startup and silent afterwards
    bool no_answer = false;          // answers nothing but still follows commands
    bool corrupt_checksum = false;   // every answer carries a wrong checksum
    bool blocked = false;            // halts at once and reports 0x62
    bool error = false;              // halts at once and reports 0x65
    bool stuck = false;              // position frozen although the state says moving
    int32_t speed_percent = 100;     // below 100 the motor falls behind: drift
    std::optional<uint8_t> raw_state;  // reported instead of the real state, e.g. an unknown one
};

// Faults of the bus and the port.
struct BusFaults {
    bool dead = false;               // every frame ends in a bus error and nobody answers
    uint32_t damaged_frames = 0;     // the next n frames of the master end in a bus error, unseen by the desk
    uint32_t corrupt_answers = 0;    // the next n answers carry a wrong checksum
    uint32_t dropped_answers = 0;    // the next n answers are missing
    uint32_t wrong_echoes = 0;       // the next n register/identifier answers start with a wrong byte, checksum correct
    bool port_refuses = false;       // Send() returns false
};

struct CommandRecord {
    uint32_t time_ms = 0;
    lin::MotorCommand command = lin::MotorCommand::kIdle;
    uint16_t position = 0;
};

struct FrameRecord {
    uint32_t time_ms = 0;
    uint8_t id = 0;
    std::vector<uint8_t> data;       // empty for a read
};

class SimulatedDesk final : public port::ILinPort {
public:
    explicit SimulatedDesk(const port::IClock& clock, const SimConfig& config = {});

    // --- port::ILinPort
    bool Send(const uint8_t* data, size_t len) override;
    size_t Receive(uint8_t* out, size_t max) override;
    bool TakeBusError() override;

    // --- Faults
    MotorFaults& Faults(lin::Side side) { return motors_[Index(side)].faults; }
    BusFaults& Bus() { return bus_; }
    // The motor has lost its reference: it reports `reported` here and counts on from there, until a
    // calibration was completed. Model choice, the real symptom is unknown.
    void LosePosition(lin::Side side, uint16_t reported);
    // The motor reports 0xA5 or 0x25 until it has received enough of the matching release commands.
    void SetLimitState(lin::Side side, uint8_t raw_state);
    // Power loss: forgets the discovery, stops at once.
    void PowerCycle();

    // --- Truth, as a ruler at the desk would show it
    int32_t Position(lin::Side side);
    void SetPosition(lin::Side side, int32_t position);
    bool Moving();
    bool RuntimeActive() const { return runtime_active_; }
    bool Calibrated(lin::Side side) const { return motors_[Index(side)].report_offset == 0; }
    bool HitEndStop() const { return hit_end_stop_; }

    // --- What the master did. Only frames with correct identifier, checksum and length are recorded.
    const std::vector<FrameRecord>& Frames() const { return frames_; }
    const std::vector<CommandRecord>& Commands() const { return commands_; }
    void ClearRecords();
    // Any of these above zero is a mistake of the master. Tests should assert Violations() == 0.
    uint32_t BadFrames() const { return bad_frames_; }                // PID, checksum, length or content wrong
    uint32_t Collisions() const { return collisions_; }               // frame sent into a running frame or answer
    uint32_t UnannouncedMotions() const { return unannounced_; }      // motion command without 0xC4 before it
    uint32_t Violations() const { return bad_frames_ + collisions_ + unannounced_; }

private:
    enum class Drive : uint8_t { kHold, kUp, kDown, kSlow, kCalibrate };

    struct Motor {
        int64_t position_u = 0;      // true position in millionths of a raw step
        int64_t velocity_u = 0;      // millionths of a raw step per ms = raw steps per second * 1000
        int32_t report_offset = 0;   // reported = true + offset
        std::optional<uint8_t> identifier;  // given during discovery, runtime node = 8 + identifier
        bool calibrated_state = false;
        uint8_t limit_state = 0;
        uint32_t releases = 0;
        MotorFaults faults;
    };

    static constexpr size_t Index(lin::Side side) { return static_cast<size_t>(side); }
    void Update();
    void StepMillisecond();
    void StepMotor(size_t index);
    void HandleFrame(uint8_t id, const std::vector<uint8_t>& data);
    void HandleDiagnostic(const std::vector<uint8_t>& d);
    void HandleCommand(uint8_t raw, uint16_t position);
    void HandleRelease(lin::MotorCommand command);
    void PrepareAnswer(uint8_t id);
    void Answer(uint8_t id, std::vector<uint8_t> data, const Motor& motor);
    uint8_t RawState(const Motor& motor) const;
    std::optional<size_t> MotorAt(uint8_t scan_address) const;
    uint8_t AssignedCount() const;

    const port::IClock& clock_;
    const SimConfig config_;
    uint32_t last_update_;
    std::array<Motor, 2> motors_{};
    BusFaults bus_;

    // Bus
    std::vector<uint8_t> answer_;
    uint32_t answer_ready_ms_ = 0;
    bool bus_busy_ = false;
    uint32_t bus_free_ms_ = 0;
    bool bus_error_ = false;

    // Discovery
    uint8_t announcements_ = 0;
    bool prepared1_ = false;
    bool prepared2_ = false;
    bool finished1_ = false;
    bool runtime_active_ = false;
    std::optional<size_t> diag_motor_;
    std::vector<uint8_t> diag_answer_;
    Motor extra_{};              // stands for the extra node when it answers
    bool diag_from_extra_ = false;

    // Motion
    Drive drive_ = Drive::kHold;
    bool announced_ = false;
    int32_t slow_target_ = 0;
    uint32_t last_command_ms_ = 0;
    bool hit_end_stop_ = false;

    std::vector<FrameRecord> frames_;
    std::vector<CommandRecord> commands_;
    uint32_t bad_frames_ = 0;
    uint32_t collisions_ = 0;
    uint32_t unannounced_ = 0;
};

}  // namespace bekantx::sim
