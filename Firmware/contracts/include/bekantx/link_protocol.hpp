// Constants and payload types of the SPI link between the ESP32-C3 (master) and the STM32 (slave).
// Source of truth: Docs/inter-controller-protocol.md. Owned by the lead; change both or neither.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bekantx::link {

inline constexpr uint8_t kSof = 0xA5;
inline constexpr uint8_t kVersion = 0x01;
inline constexpr uint8_t kVersionMinor = 0x00;
inline constexpr size_t kHeaderSize = 8;
inline constexpr size_t kCrcSize = 2;
inline constexpr size_t kMaxFrameSize = 64;
inline constexpr size_t kMaxPayloadSize = kMaxFrameSize - kHeaderSize - kCrcSize;
// Every chip-select period transfers exactly this many bytes in both directions (padding 0x00).
inline constexpr size_t kTransactionSize = 64;

inline constexpr uint32_t kLeaseDefaultMs = 500;
inline constexpr uint32_t kLeaseMinMs = 100;
inline constexpr uint32_t kLeaseMaxMs = 1000;
inline constexpr uint32_t kKeepalivePeriodMs = 100;
inline constexpr uint32_t kRequestTimeoutMs = 50;
inline constexpr uint32_t kMaxRetries = 1;
inline constexpr uint32_t kPollAfterRequestMs = 5;
inline constexpr uint32_t kPollIdleMs = 50;

enum class FrameType : uint8_t {
    kRequest = 0x10,
    kPoll = 0x11,
    kResponse = 0x20,
    kEvent = 0x30,
    kIdle = 0x40,
};

enum class Opcode : uint8_t {
    kPoll = 0x00,
    kPing = 0x01,
    kGetProtocolInfo = 0x02,
    kGetStatusSummary = 0x03,
    kGetExtendedStatus = 0x04,
    kGetFaults = 0x05,
    kClearFaults = 0x06,
    kAcquireLease = 0x10,
    kKeepalive = 0x11,
    kReleaseLease = 0x12,
    kMoveUp = 0x20,
    kMoveDown = 0x21,
    kStop = 0x22,
    kMoveToPosition = 0x23,
    kGetPosition = 0x24,
    kCalibrateStart = 0x25,
    kMemoryList = 0x30,
    kMemoryRead = 0x31,
    kMemoryWrite = 0x32,
    kMemoryDelete = 0x33,
    kMemoryRecall = 0x34,
};

enum class Status : uint8_t {
    kOk = 0x00,
    kAccepted = 0x01,
    kPending = 0x02,
    kIdle = 0x03,
    kReplayed = 0x04,  // reserved: a replay returns the cached response unchanged
    kInvalidOpcode = 0x10,
    kInvalidLength = 0x11,
    kInvalidState = 0x12,
    kAccessDenied = 0x13,
    kBusy = 0x14,
    kRangeError = 0x15,
    kUnsupported = 0x16,
    kSafetyRejected = 0x17,
    kFaultActive = 0x18,
    kLeaseRequired = 0x19,
    kLeaseExpired = 0x1A,
    kCalibrationRequired = 0x1B,
    kNotFound = 0x1C,
    kProtocolError = 0x1D,
};

enum class EventCode : uint8_t {
    kFaultRaised = 0x20,
    kFaultCleared = 0x21,
    kCollisionDetected = 0x22,
    kMotionComplete = 0x23,
    kMotionAborted = 0x24,
    kLeaseExpired = 0x25,
    kTransportError = 0x26,
    kStateChanged = 0x27,
};

// CMD_MEMORY_WRITE.mode
enum class MemoryWriteMode : uint8_t { kCurrentPosition = 0, kGivenPosition = 1 };
// CMD_CALIBRATE_START.mode: only 0 is defined, everything else is STATUS_RANGE_ERROR.
inline constexpr uint8_t kCalibrateModeNormal = 0;
// CMD_STOP response
enum class StopState : uint8_t { kAlreadyStopped = 0, kStopping = 1 };

// GET_PROTOCOL_INFO.capabilities_bitmap_0
inline constexpr uint8_t kCapMemory = 1u << 0;
inline constexpr uint8_t kCapCalibration = 1u << 1;
inline constexpr uint8_t kCapEvents = 1u << 2;

// GET_EXTENDED_STATUS.status_flags
inline constexpr uint16_t kFlagRemoteActive = 1u << 0;
inline constexpr uint16_t kFlagLocalOverride = 1u << 1;
inline constexpr uint16_t kFlagPositionValid = 1u << 2;
inline constexpr uint16_t kFlagRestricted = 1u << 3;
inline constexpr uint16_t kFlagLeaseActive = 1u << 4;

// supply_mv value when the hardware cannot measure the supply (rev A of the board cannot).
inline constexpr uint16_t kSupplyUnknown = 0xFFFF;

// Decoded view of one frame. `payload` holds `len` valid bytes.
struct Frame {
    FrameType type = FrameType::kIdle;
    uint8_t flags = 0;
    uint8_t seq = 0;
    uint8_t code = 0;  // opcode, status or event code, depending on type
    uint8_t arg = 0;
    uint8_t len = 0;
    uint8_t payload[kMaxPayloadSize] = {};
};

// --- Payloads. Field order = wire order, all integers little-endian. ------------------------------

struct EventPayload { uint16_t fault_code; };                             // every event
struct PingPayload { uint32_t nonce; };                                   // request and response
struct ProtocolInfo { uint8_t major; uint8_t minor; uint8_t max_frame_size; uint8_t caps0; uint8_t caps1; };  // + 2 reserved bytes on the wire
struct StatusSummary {
    uint8_t system_state;       // desk::SystemState
    uint8_t motion_state;       // desk::MotionState
    uint8_t calibration_state;  // desk::CalibrationState
    uint8_t limit_flags;        // desk::kLimitUpper / kLimitLower
    uint16_t fault_flags;       // active faults, desk::kFault*
    uint16_t event_counter;
    int32_t current_position;   // 0.1 mm above the lower limit
    int32_t target_position;
};
struct ExtendedStatus {
    int32_t lower_limit;        // always 0 by definition of the coordinate system
    int32_t upper_limit;
    uint16_t supply_mv;
    uint16_t transport_error_count;
    uint16_t last_fault_code;   // desk::FaultCode
    uint16_t status_flags;
    int32_t lower_limit_height; // 0.1 mm above the floor
};
struct FaultInfo { uint16_t active; uint16_t latched; uint16_t last_fault_code; uint16_t last_event_code; };
struct ClearFaultsRequest { uint16_t clear_mask; };
struct ClearFaultsResponse { uint16_t remaining_latched; };
struct AcquireLeaseRequest { uint16_t requested_timeout_ms; uint32_t client_nonce; };
struct AcquireLeaseResponse { uint16_t lease_id; uint16_t granted_timeout_ms; uint32_t client_nonce; };
struct LeasePayload { uint16_t lease_id; };  // KEEPALIVE, RELEASE, MOVE_UP, MOVE_DOWN requests; RELEASE response
struct KeepaliveResponse { uint16_t lease_id; uint16_t remaining_timeout_ms; };
struct MoveResponse { uint8_t accepted_motion_source; };  // desk::Source
struct StopRequest { uint16_t lease_id; uint8_t reason_code; };  // lease_id may be 0, desk::StopReason
struct StopResponse { uint8_t stop_state; };
struct MoveToRequest { uint16_t lease_id; int32_t target_position; };
struct MoveToResponse { int32_t accepted_target_position; };
struct PositionInfo { int32_t current_position; int32_t target_position; uint8_t position_valid; uint8_t moving; };
struct CalibrateRequest { uint16_t lease_id; uint8_t mode; };
struct CalibrateResponse { uint8_t calibration_state; };
struct MemoryList { uint8_t slot_count; uint8_t valid_bitmap; };          // + 2 reserved bytes on the wire
struct MemorySlotRequest { uint8_t slot_index; };                         // READ, DELETE
struct MemoryReadResponse { uint8_t slot_index; uint8_t valid; int32_t stored_position; };   // u16 reserved after valid
struct MemoryWriteRequest { uint8_t slot_index; uint8_t mode; int32_t stored_position; };    // u16 reserved after mode
struct MemoryValidResponse { uint8_t slot_index; uint8_t valid; };        // WRITE, DELETE
struct MemoryRecallRequest { uint16_t lease_id; uint8_t slot_index; };
struct MemoryRecallResponse { uint8_t slot_index; int32_t accepted_target_position; };

// Wire sizes in bytes (also the only accepted LEN values).
template <typename T> inline constexpr uint8_t kWireSize = 0;
template <> inline constexpr uint8_t kWireSize<EventPayload> = 2;
template <> inline constexpr uint8_t kWireSize<PingPayload> = 4;
template <> inline constexpr uint8_t kWireSize<ProtocolInfo> = 7;
template <> inline constexpr uint8_t kWireSize<StatusSummary> = 16;
template <> inline constexpr uint8_t kWireSize<ExtendedStatus> = 20;
template <> inline constexpr uint8_t kWireSize<FaultInfo> = 8;
template <> inline constexpr uint8_t kWireSize<ClearFaultsRequest> = 2;
template <> inline constexpr uint8_t kWireSize<ClearFaultsResponse> = 2;
template <> inline constexpr uint8_t kWireSize<AcquireLeaseRequest> = 6;
template <> inline constexpr uint8_t kWireSize<AcquireLeaseResponse> = 8;
template <> inline constexpr uint8_t kWireSize<LeasePayload> = 2;
template <> inline constexpr uint8_t kWireSize<KeepaliveResponse> = 4;
template <> inline constexpr uint8_t kWireSize<MoveResponse> = 1;
template <> inline constexpr uint8_t kWireSize<StopRequest> = 3;
template <> inline constexpr uint8_t kWireSize<StopResponse> = 1;
template <> inline constexpr uint8_t kWireSize<MoveToRequest> = 6;
template <> inline constexpr uint8_t kWireSize<MoveToResponse> = 4;
template <> inline constexpr uint8_t kWireSize<PositionInfo> = 10;
template <> inline constexpr uint8_t kWireSize<CalibrateRequest> = 3;
template <> inline constexpr uint8_t kWireSize<CalibrateResponse> = 1;
template <> inline constexpr uint8_t kWireSize<MemoryList> = 4;
template <> inline constexpr uint8_t kWireSize<MemorySlotRequest> = 1;
template <> inline constexpr uint8_t kWireSize<MemoryReadResponse> = 8;
template <> inline constexpr uint8_t kWireSize<MemoryWriteRequest> = 8;
template <> inline constexpr uint8_t kWireSize<MemoryValidResponse> = 2;
template <> inline constexpr uint8_t kWireSize<MemoryRecallRequest> = 3;
template <> inline constexpr uint8_t kWireSize<MemoryRecallResponse> = 5;

}  // namespace bekantx::link
