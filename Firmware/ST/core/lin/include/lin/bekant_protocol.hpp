// Every constant of the BEKANT LIN protocol, and nowhere else.
//
// REVERSE-ENGINEERED AND UNVERIFIED: taken from public projects (Docs/bekant-lin-protocol.md), never
// checked against our own desk. Compare with a logic-analyser capture before the first connection.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bekantx::lin {

// --- Nodes (Docs section 5) ---------------------------------------------------------------------
inline constexpr uint8_t kNodeAux1 = 1;        // polled, does not answer
inline constexpr uint8_t kNodeMotorLeft = 8;
inline constexpr uint8_t kNodeMotorRight = 9;
inline constexpr uint8_t kNodeAux16 = 16;      // polled, does not answer
inline constexpr uint8_t kNodeHeartbeat = 17;
inline constexpr uint8_t kNodeCommand = 18;
inline constexpr uint8_t kNodeDiagRequest = 0x3C;
inline constexpr uint8_t kNodeDiagAnswer = 0x3D;

inline constexpr size_t kRuntimeSize = 3;      // data bytes of a runtime frame
inline constexpr size_t kDiagSize = 8;         // data bytes of a diagnostic frame

// --- Commands to node 18 (Docs sections 7.2 and 9) ----------------------------------------------
enum class MotorCommand : uint8_t {
    kIdle = 0xFC,
    kAnnounce = 0xC4,         // one cycle before any motion or calibration
    kCalibrate = 0xBD,
    kCalibrateEnd = 0xBC,
    kUp = 0x86,
    kDown = 0x85,
    kSlow = 0x87,             // final approach, position field = target
    kStop = 0x84,
    kLimitStart = 0x80,
    kLimitHigh = 0x82,
    kLimitLow = 0x81,
    kReleaseLimitA = 0xBF,    // answer to state 0xA5 after startup
    kReleaseLimitB = 0xFF,    // answer to state 0x25 after startup
};
inline constexpr uint16_t kReleasePosition = 0xFFF6;

// --- Motor state byte (Docs section 10) ---------------------------------------------------------
inline constexpr uint8_t kRawStateIdle = 0x00;
inline constexpr uint8_t kRawStateCalibrated = 0x01;
inline constexpr uint8_t kRawStateMoving = 0x02;
inline constexpr uint8_t kRawStateMovingSlow = 0x03;
inline constexpr uint8_t kRawStateCalibrating = 0x04;
inline constexpr uint8_t kRawStateLimitA = 0xA5;
inline constexpr uint8_t kRawStateLimitB = 0x25;
inline constexpr uint8_t kRawStateBlocked = 0x62;
inline constexpr uint8_t kRawStateError = 0x65;

// --- Startup (Docs section 8) -------------------------------------------------------------------
inline constexpr uint8_t kFill = 0xFF;
inline constexpr uint8_t kBroadcast = 0xFF;        // first byte of the announcement
inline constexpr uint8_t kGroup = 0xD0;            // first byte of pre- and postprocessing
inline constexpr uint8_t kStartupIdentifier = 0x07;
inline constexpr uint8_t kOpScan = 0x02;
inline constexpr uint8_t kOpWriteIdentifier = 0x04;
inline constexpr uint8_t kOpReadRegister = 0x06;
inline constexpr uint8_t kNodeFoundNo = 0xFF;
inline constexpr uint8_t kNodeFoundYes = 0x00;
inline constexpr uint8_t kIdentifierAck = 0xFF;    // first byte of the answer to an identifier write
inline constexpr uint8_t kAnnouncements = 2;
inline constexpr uint8_t kScanNodes = 8;           // scan addresses 0..7

// Read in this order. The answer is [register, value, ...]; this layout is missing in our document
// and was taken from the lyft_mk2 source.
inline constexpr uint8_t kRegProperty = 0x09;
inline constexpr uint8_t kRegLowerHigh = 0x0A;
inline constexpr uint8_t kRegLowerLow = 0x0B;
inline constexpr uint8_t kRegUpperHigh = 0x0C;
inline constexpr uint8_t kRegUpperLow = 0x0D;
inline constexpr size_t kRegisterCount = 5;

// Startup timing in slots (Docs section 7.1).
inline constexpr uint8_t kRequestToReadSlots = 2;
inline constexpr uint8_t kReadToAnswerSlots = 2;   // an 8-byte answer takes 6.5 ms, more than one slot
inline constexpr uint8_t kAnswerToRequestSlots = 3;

// --- Runtime schedule (Docs section 7): slot numbers inside one cycle ---------------------------
inline constexpr uint8_t kSlotHeartbeat = 0;
inline constexpr uint8_t kSlotReadLeft = 1;
inline constexpr uint8_t kSlotReadRight = 2;
inline constexpr uint8_t kSlotAux16First = 3;
inline constexpr uint8_t kSlotAux16Last = 8;
inline constexpr uint8_t kSlotAux1 = 9;
inline constexpr uint8_t kSlotCommand = 10;
inline constexpr uint8_t kSlotAfterCommand = 11;
inline constexpr uint8_t kMinSlotsPerCycle = 12;

// --- Decoded view -------------------------------------------------------------------------------
enum class Side : uint8_t { kLeft = 0, kRight = 1 };
inline constexpr size_t kMotorCount = 2;

// kUnknown is the zero value on purpose: data that was never filled in must not look like "idle".
enum class MotorState : uint8_t {
    kUnknown = 0,
    kIdle,
    kCalibrated,
    kMoving,
    kMovingSlow,
    kCalibrating,
    kLimitA,
    kLimitB,
    kBlocked,
    kError,
};

constexpr MotorState DecodeMotorState(uint8_t raw) {
    switch (raw) {
        case kRawStateIdle: return MotorState::kIdle;
        case kRawStateCalibrated: return MotorState::kCalibrated;
        case kRawStateMoving: return MotorState::kMoving;
        case kRawStateMovingSlow: return MotorState::kMovingSlow;
        case kRawStateCalibrating: return MotorState::kCalibrating;
        case kRawStateLimitA: return MotorState::kLimitA;
        case kRawStateLimitB: return MotorState::kLimitB;
        case kRawStateBlocked: return MotorState::kBlocked;
        case kRawStateError: return MotorState::kError;
        default: return MotorState::kUnknown;
    }
}

}  // namespace bekantx::lin
