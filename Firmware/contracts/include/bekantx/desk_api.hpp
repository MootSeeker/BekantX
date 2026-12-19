// API of the desk controller. Implemented by desk::DeskController; used by the local UI and the target.
#pragma once

#include <cstdint>

namespace bekantx::desk {

// Positions are int32 in 0.1 mm above the lower limit of the desk.

// kRemote: a caller that is not a key of the board, with stricter rules (see IDeskController). Nothing uses it since the
// ESP32 was removed (2026-12-19); it stays tested for a later service command over USB.
enum class Source : uint8_t { kNone = 0, kLocal = 1, kRemote = 2 };

enum class StopReason : uint8_t { kUser = 0, kOther = 1 };

enum class SystemState : uint8_t {
    kBoot = 0,         // no LIN traffic yet
    kStartup = 1,      // LIN discovery running
    kReady = 2,        // position valid, all functions available
    kRestricted = 3,   // position or limits not trustworthy: only local hold-to-run and local calibration
    kCalibrating = 4,
    kFault = 5,        // a blocking fault is active: no motion at all
};

enum class MotionState : uint8_t { kIdle = 0, kMovingUp = 1, kMovingDown = 2, kStopping = 3, kCalibrating = 4 };

enum class CalibrationState : uint8_t { kUnknown = 0, kValid = 1, kRunning = 2, kFailed = 3 };

inline constexpr uint8_t kLimitUpper = 1u << 0;
inline constexpr uint8_t kLimitLower = 1u << 1;

// Fault bits. "Blocking" faults forbid every motion while their condition lasts.
// The others stop the running motion, then forbid automatic and remote motion until they are
// acknowledged: by a new local key press that starts a motion, or by ClearFaults().
// After a stop by obstruction or drift the direction of that motion stays refused (kFaultActive), also
// for local keys, until the desk has really moved the other way (and is level again after drift) or
// ClearFaults() was called and the condition is gone. Never both directions: the keys alone must
// always be able to free the desk.
inline constexpr uint16_t kFaultObstruction = 1u << 0;  // motor reports blocked, or no progress
inline constexpr uint16_t kFaultMotorError = 1u << 1;   // motor state 0x65 or unknown (blocking)
inline constexpr uint16_t kFaultDrift = 1u << 2;        // left/right difference too large
inline constexpr uint16_t kFaultLinLost = 1u << 3;      // motor data missing (blocking)
inline constexpr uint16_t kFaultStartup = 1u << 4;      // no motor found, retry running (blocking)
inline constexpr uint16_t kFaultStorage = 1u << 5;      // stored data invalid, defaults active (never stops motion)
inline constexpr uint16_t kFaultPosition = 1u << 6;     // position implausible: restricted mode
inline constexpr uint16_t kFaultInternal = 1u << 7;     // failed self check (blocking)
inline constexpr uint16_t kBlockingFaults = kFaultMotorError | kFaultLinLost | kFaultStartup | kFaultInternal;

// last_fault_code: 0 = none, otherwise bit number + 1.
using FaultCode = uint16_t;

enum class Result : uint8_t {
    kAccepted,
    kAlreadyThere,   // MoveTo within the tolerance: no motion, treated as success
    kNotReady,       // boot, startup, calibration running, or the desk is still braking
    kRestricted,     // needs a valid position
    kFaultActive,
    kOutOfRange,
    kLocalOverride,  // a local key is in use, remote command refused
    kAtLimit,        // already at the limit in this direction
};

enum class DeskEventType : uint8_t {
    kFaultRaised, kFaultCleared, kObstruction, kMotionComplete, kMotionAborted, kStateChanged,
};
struct DeskEvent {
    DeskEventType type = DeskEventType::kStateChanged;
    uint16_t fault_code = 0;
};

struct Snapshot {
    SystemState system = SystemState::kBoot;
    MotionState motion = MotionState::kIdle;
    CalibrationState calibration = CalibrationState::kUnknown;
    Source motion_source = Source::kNone;
    uint8_t limit_flags = 0;
    uint16_t active_faults = 0;
    uint16_t latched_faults = 0;   // stays set until ClearFaults()
    FaultCode last_fault = 0;
    bool position_valid = false;
    bool local_override = false;
    int32_t position = 0;
    int32_t target = 0;            // equals position while no automatic motion runs
    int32_t upper_limit = 0;
    int32_t lower_limit_height = 0;  // 0.1 mm above the floor
};

class IDeskController {
public:
    virtual ~IDeskController() = default;

    // Continuous motion. It runs until Stop(), a limit, a fault, or until `hold_ms` elapse without
    // RefreshHold(source). The controller enforces the hold itself, so a dead caller stops the desk.
    // A request against the running direction only stops the desk and returns kNotReady: the desk never
    // reverses on its own, the caller needs a new key press or command after the standstill.
    virtual Result MoveUp(Source source, uint32_t hold_ms) = 0;
    virtual Result MoveDown(Source source, uint32_t hold_ms) = 0;

    // Automatic motion. With Source::kRemote the same hold rule applies; with Source::kLocal no hold.
    virtual Result MoveTo(Source source, int32_t position, uint32_t hold_ms) = 0;

    virtual Result StartCalibration(Source source, uint32_t hold_ms) = 0;

    // Extends the hold to now + hold_ms. Ignored if the running motion belongs to another source.
    virtual void RefreshHold(Source source, uint32_t hold_ms) = 0;

    // Always allowed, in every state, from every source and for every reason: a remote stop also ends
    // a local motion. Returns true if something was moving.
    virtual bool Stop(Source source, StopReason reason) = 0;

    // Local key activity: while set, remote motion commands are refused and remote motion is stopped.
    virtual void SetLocalOverride(bool active) = 0;

    // Clears the latched faults in `mask` and acknowledges non-blocking active faults. A fault whose
    // condition still exists stays. Returns the remaining latched faults.
    virtual uint16_t ClearFaults(uint16_t mask) = 0;

    // For faults detected outside the controller (kFaultStorage, kFaultInternal).
    virtual void ReportFault(uint16_t fault_bit) = 0;

    virtual Snapshot GetSnapshot() const = 0;

    // Bounded queue, oldest event first. When it is full the oldest event is dropped.
    virtual bool PopEvent(DeskEvent& out) = 0;
};

// Stored desk positions. Implemented by storage::SettingsStore.
class IMemorySlots {
public:
    virtual ~IMemorySlots() = default;
    virtual uint8_t SlotCount() const = 0;
    virtual bool Read(uint8_t slot, int32_t& position) const = 0;  // false: empty or no such slot
    virtual bool Write(uint8_t slot, int32_t position) = 0;        // false: no such slot
    virtual bool Delete(uint8_t slot) = 0;                         // false: no such slot
};

}  // namespace bekantx::desk
