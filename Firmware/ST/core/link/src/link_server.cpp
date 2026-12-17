#include "link/link_server.hpp"

#include <algorithm>

#include "bekantx/link_codec.hpp"

namespace bekantx::link {
namespace {

using desk::Source;
using desk::StopReason;

// Section 13.1 of the protocol document.
Status ToStatus(desk::Result result) {
    switch (result) {
        case desk::Result::kAccepted: return Status::kAccepted;
        case desk::Result::kAlreadyThere: return Status::kOk;
        case desk::Result::kNotReady: return Status::kInvalidState;
        case desk::Result::kRestricted: return Status::kCalibrationRequired;
        case desk::Result::kFaultActive: return Status::kFaultActive;
        case desk::Result::kOutOfRange:
        case desk::Result::kAtLimit: return Status::kRangeError;
        case desk::Result::kLocalOverride: return Status::kSafetyRejected;
    }
    return Status::kSafetyRejected;
}

EventCode ToEventCode(desk::DeskEventType type) {
    switch (type) {
        case desk::DeskEventType::kFaultRaised: return EventCode::kFaultRaised;
        case desk::DeskEventType::kFaultCleared: return EventCode::kFaultCleared;
        case desk::DeskEventType::kObstruction: return EventCode::kCollisionDetected;
        case desk::DeskEventType::kMotionComplete: return EventCode::kMotionComplete;
        case desk::DeskEventType::kMotionAborted: return EventCode::kMotionAborted;
        case desk::DeskEventType::kStateChanged: return EventCode::kStateChanged;
    }
    return EventCode::kStateChanged;
}

// A stop is never refused, so an unknown reason is not an error.
StopReason ToStopReason(uint8_t code) {
    return code <= static_cast<uint8_t>(StopReason::kOther) ? static_cast<StopReason>(code) : StopReason::kOther;
}

void Reply(Frame& response, Status status) {
    response.code = static_cast<uint8_t>(status);
    response.len = 0;
}

template <typename T> void Reply(Frame& response, Status status, const T& payload) {
    response.code = static_cast<uint8_t>(status);
    Put(response, payload);
}

// Reads the payload, or answers that its length is wrong.
template <typename T> bool Parse(const Frame& request, Frame& response, T& out) {
    if (Get(request, out)) return true;
    Reply(response, Status::kInvalidLength);
    return false;
}

bool ParseEmpty(const Frame& request, Frame& response) {
    if (request.len == 0) return true;
    Reply(response, Status::kInvalidLength);
    return false;
}

}  // namespace

// --- Transport ---------------------------------------------------------------------------------

void LinkServer::OnTransaction(const uint8_t* rx, bool complete) {
    if (!complete) {
        // The prepared frame stays in its queue and is offered again.
        CountTransportError();
        return;
    }
    if (prepared_ == Prepared::kResponse) responses_.Pop();
    if (prepared_ == Prepared::kEvent) events_.Pop();
    prepared_ = Prepared::kNothing;

    Frame frame;
    if (DecodeFrame(rx, kTransactionSize, frame) == DecodeResult::kOk) {
        if (frame.type == FrameType::kRequest) {
            HandleRequest(frame);
            return;
        }
        const bool is_poll = frame.type == FrameType::kPoll &&
                             frame.code == static_cast<uint8_t>(Opcode::kPoll) && frame.len == 0;
        if (is_poll) return;
    }
    CountTransportError();
    RaiseEvent(EventCode::kTransportError, 0);
}

void LinkServer::PrepareTx(uint8_t (&tx)[kTransactionSize]) {
    Frame frame;
    if (responses_.Size() > 0) {
        prepared_ = Prepared::kResponse;
        frame = responses_.At(0);
    } else if (events_.Size() > 0) {
        prepared_ = Prepared::kEvent;
        frame.type = FrameType::kEvent;
        frame.code = static_cast<uint8_t>(events_.At(0).code);
        Put(frame, EventPayload{events_.At(0).fault_code});
    } else {
        prepared_ = Prepared::kNothing;
        frame.type = FrameType::kIdle;
        frame.code = static_cast<uint8_t>(Status::kIdle);
    }
    (void)EncodeFrame(frame, tx);  // cannot fail: no payload of ours exceeds the maximum
}

void LinkServer::Tick() {
    ExpireLease();
    desk::DeskEvent event;
    while (desk_.PopEvent(event)) RaiseEvent(ToEventCode(event.type), event.fault_code);
}

void LinkServer::CountTransportError() {
    if (transport_errors_ < UINT16_MAX) ++transport_errors_;
}

void LinkServer::QueueResponse(const Frame& response) {
    // Full only if the caller skips PrepareTx(); the secondary then gets the oldest answer by its retry.
    if (!responses_.Push(response) && prepared_ == Prepared::kResponse) prepared_ = Prepared::kNothing;
}

void LinkServer::RaiseEvent(EventCode code, uint16_t fault_code) {
    ++event_counter_;
    last_event_code_ = static_cast<uint16_t>(code);
    // These two only say "look again". One of them in the queue is enough, and a disturbed line must
    // not push out the events that matter.
    if (code == EventCode::kTransportError || code == EventCode::kStateChanged) {
        for (size_t i = prepared_ == Prepared::kEvent ? 1 : 0; i < events_.Size(); ++i) {
            if (events_.At(i).code == code) return;
        }
    }
    // If the dropped entry was the prepared one, the next transaction must not remove its successor.
    if (!events_.Push({code, fault_code}) && prepared_ == Prepared::kEvent) prepared_ = Prepared::kNothing;
}

// --- Requests ----------------------------------------------------------------------------------

void LinkServer::HandleRequest(const Frame& request) {
    ExpireLease();  // the decision must not depend on when Tick() ran last

    Frame response;
    response.type = FrameType::kResponse;
    response.seq = request.seq;
    response.arg = request.code;

    if (request.seq == 0) {
        Reply(response, Status::kProtocolError);
        QueueResponse(response);
        return;
    }
    if (IsDuplicate(request)) {
        // Stopping twice does no harm, while ignoring a stop does: a restarted secondary may send the
        // same bytes again although a new motion runs.
        if (request.code == static_cast<uint8_t>(Opcode::kStop)) Stop(request, response);
        QueueResponse(cached_response_);
        return;
    }
    Execute(request, response);
    cached_request_ = request;
    cached_response_ = response;
    cache_valid_ = true;
    QueueResponse(response);
}

bool LinkServer::IsDuplicate(const Frame& request) const {
    return cache_valid_ && request.seq == cached_request_.seq && request.code == cached_request_.code &&
           request.len == cached_request_.len &&
           std::equal(request.payload, request.payload + request.len, cached_request_.payload);
}

void LinkServer::Execute(const Frame& request, Frame& response) {
    switch (static_cast<Opcode>(request.code)) {
        case Opcode::kPoll:  // only valid as a poll frame
            Reply(response, Status::kProtocolError);
            return;
        case Opcode::kPing: {
            PingPayload ping{};
            if (Parse(request, response, ping)) Reply(response, Status::kOk, ping);
            return;
        }
        case Opcode::kGetProtocolInfo:
            if (!ParseEmpty(request, response)) return;
            Reply(response, Status::kOk,
                  ProtocolInfo{kVersion, kVersionMinor, kMaxFrameSize, kCapMemory | kCapCalibration | kCapEvents, 0});
            return;
        case Opcode::kGetStatusSummary:
            if (ParseEmpty(request, response)) GetStatusSummary(response);
            return;
        case Opcode::kGetExtendedStatus:
            if (ParseEmpty(request, response)) GetExtendedStatus(response);
            return;
        case Opcode::kGetFaults: {
            if (!ParseEmpty(request, response)) return;
            const desk::Snapshot s = desk_.GetSnapshot();
            Reply(response, Status::kOk, FaultInfo{s.active_faults, s.latched_faults, s.last_fault, last_event_code_});
            return;
        }
        case Opcode::kClearFaults: {
            ClearFaultsRequest r{};
            if (Parse(request, response, r)) {
                Reply(response, Status::kOk, ClearFaultsResponse{desk_.ClearFaults(r.clear_mask)});
            }
            return;
        }
        case Opcode::kGetPosition: {
            if (!ParseEmpty(request, response)) return;
            const desk::Snapshot s = desk_.GetSnapshot();
            const bool moving = s.motion != desk::MotionState::kIdle;
            Reply(response, Status::kOk,
                  PositionInfo{s.position, s.target, uint8_t{s.position_valid}, uint8_t{moving}});
            return;
        }
        case Opcode::kAcquireLease: AcquireLease(request, response); return;
        case Opcode::kKeepalive: Keepalive(request, response); return;
        case Opcode::kReleaseLease: ReleaseLease(request, response); return;
        case Opcode::kMoveUp:
        case Opcode::kMoveDown: Move(request, response); return;
        case Opcode::kStop: Stop(request, response); return;
        case Opcode::kMoveToPosition: MoveToPosition(request, response); return;
        case Opcode::kCalibrateStart: StartCalibration(request, response); return;
        case Opcode::kMemoryList:
            if (ParseEmpty(request, response)) MemoryList(response);
            return;
        case Opcode::kMemoryRead: MemoryRead(request, response); return;
        case Opcode::kMemoryWrite: MemoryWrite(request, response); return;
        case Opcode::kMemoryDelete: MemoryDelete(request, response); return;
        case Opcode::kMemoryRecall: MemoryRecall(request, response); return;
    }
    Reply(response, Status::kInvalidOpcode);
}

void LinkServer::GetStatusSummary(Frame& response) const {
    const desk::Snapshot s = desk_.GetSnapshot();
    StatusSummary p{};
    p.system_state = static_cast<uint8_t>(s.system);
    p.motion_state = static_cast<uint8_t>(s.motion);
    p.calibration_state = static_cast<uint8_t>(s.calibration);
    p.limit_flags = s.limit_flags;
    p.fault_flags = s.active_faults;
    p.event_counter = event_counter_;
    p.current_position = s.position;
    p.target_position = s.target;
    Reply(response, Status::kOk, p);
}

void LinkServer::GetExtendedStatus(Frame& response) const {
    const desk::Snapshot s = desk_.GetSnapshot();
    uint32_t flags = 0;
    if (s.motion != desk::MotionState::kIdle && s.motion_source == Source::kRemote) flags |= kFlagRemoteActive;
    if (s.local_override) flags |= kFlagLocalOverride;
    if (s.position_valid) flags |= kFlagPositionValid;
    if (s.system == desk::SystemState::kRestricted) flags |= kFlagRestricted;
    if (lease_.active) flags |= kFlagLeaseActive;

    ExtendedStatus p{};
    p.lower_limit = 0;
    p.upper_limit = s.upper_limit;
    p.supply_mv = kSupplyUnknown;
    p.transport_error_count = transport_errors_;
    p.last_fault_code = s.last_fault;
    p.status_flags = static_cast<uint16_t>(flags);
    p.lower_limit_height = s.lower_limit_height;
    Reply(response, Status::kOk, p);
}

// --- Lease (section 8) -------------------------------------------------------------------------

void LinkServer::ExpireLease() {
    if (!lease_.active || clock_.NowMs() - lease_.refreshed_ms < lease_.timeout_ms) return;
    EndLease(StopReason::kLinkLost);
    RaiseEvent(EventCode::kLeaseExpired, 0);
}

void LinkServer::EndLease(StopReason reason) {
    if (!lease_.active) return;
    lease_.active = false;
    // Everything but a local motion: that one must not suffer from the secondary.
    if (lease_.motion_started && desk_.GetSnapshot().motion_source != Source::kLocal) {
        (void)desk_.Stop(Source::kRemote, reason);
    }
}

uint32_t LinkServer::LeaseRemainingMs() const {
    const uint32_t elapsed = clock_.NowMs() - lease_.refreshed_ms;
    return elapsed < lease_.timeout_ms ? lease_.timeout_ms - elapsed : 0;
}

bool LinkServer::CheckLease(uint16_t id, Frame& response) const {
    if (lease_.active && id == lease_.id) return true;
    if (id == 0) {
        Reply(response, Status::kLeaseRequired);
    } else if (lease_.active) {
        Reply(response, Status::kAccessDenied);
    } else {
        Reply(response, id == lease_.id ? Status::kLeaseExpired : Status::kLeaseRequired);
    }
    return false;
}

void LinkServer::AcquireLease(const Frame& request, Frame& response) {
    AcquireLeaseRequest r{};
    if (!Parse(request, response, r)) return;
    EndLease(StopReason::kOther);
    if (++last_lease_id_ == 0) ++last_lease_id_;
    lease_ = Lease{};
    lease_.active = true;
    lease_.id = last_lease_id_;
    lease_.timeout_ms = std::clamp<uint32_t>(r.requested_timeout_ms, kLeaseMinMs, kLeaseMaxMs);
    lease_.refreshed_ms = clock_.NowMs();
    Reply(response, Status::kOk,
          AcquireLeaseResponse{lease_.id, static_cast<uint16_t>(lease_.timeout_ms), r.client_nonce});
}

void LinkServer::Keepalive(const Frame& request, Frame& response) {
    LeasePayload r{};
    if (!Parse(request, response, r) || !CheckLease(r.lease_id, response)) return;
    lease_.refreshed_ms = clock_.NowMs();
    desk_.RefreshHold(Source::kRemote, lease_.timeout_ms);
    Reply(response, Status::kOk, KeepaliveResponse{lease_.id, static_cast<uint16_t>(lease_.timeout_ms)});
}

void LinkServer::ReleaseLease(const Frame& request, Frame& response) {
    LeasePayload r{};
    if (!Parse(request, response, r) || !CheckLease(r.lease_id, response)) return;
    EndLease(StopReason::kOther);
    Reply(response, Status::kOk, r);
}

// --- Motion ------------------------------------------------------------------------------------

bool LinkServer::FinishMotion(desk::Result result, Frame& response) {
    Reply(response, ToStatus(result));
    if (result == desk::Result::kAccepted) lease_.motion_started = true;
    return result == desk::Result::kAccepted || result == desk::Result::kAlreadyThere;
}

void LinkServer::Move(const Frame& request, Frame& response) {
    LeasePayload r{};
    if (!Parse(request, response, r) || !CheckLease(r.lease_id, response)) return;
    const bool up = request.code == static_cast<uint8_t>(Opcode::kMoveUp);
    const uint32_t hold = LeaseRemainingMs();
    if (FinishMotion(up ? desk_.MoveUp(Source::kRemote, hold) : desk_.MoveDown(Source::kRemote, hold), response)) {
        Put(response, MoveResponse{static_cast<uint8_t>(Source::kRemote)});
    }
}

void LinkServer::Stop(const Frame& request, Frame& response) {
    StopRequest r{};
    if (!Parse(request, response, r)) return;
    const bool was_moving = desk_.Stop(Source::kRemote, ToStopReason(r.reason_code));
    const StopState state = was_moving ? StopState::kStopping : StopState::kAlreadyStopped;
    Reply(response, Status::kOk, StopResponse{static_cast<uint8_t>(state)});
}

void LinkServer::MoveToPosition(const Frame& request, Frame& response) {
    MoveToRequest r{};
    if (!Parse(request, response, r) || !CheckLease(r.lease_id, response)) return;
    if (FinishMotion(desk_.MoveTo(Source::kRemote, r.target_position, LeaseRemainingMs()), response)) {
        Put(response, MoveToResponse{r.target_position});
    }
}

void LinkServer::StartCalibration(const Frame& request, Frame& response) {
    CalibrateRequest r{};
    if (!Parse(request, response, r) || !CheckLease(r.lease_id, response)) return;
    if (r.mode != kCalibrateModeNormal) {
        Reply(response, Status::kRangeError);
        return;
    }
    if (FinishMotion(desk_.StartCalibration(Source::kRemote, LeaseRemainingMs()), response)) {
        Put(response, CalibrateResponse{static_cast<uint8_t>(desk_.GetSnapshot().calibration)});
    }
}

// --- Memory positions --------------------------------------------------------------------------

void LinkServer::MemoryList(Frame& response) const {
    const uint8_t count = memory_.SlotCount();
    uint32_t valid = 0;
    for (uint8_t i = 0; i < count && i < 8; ++i) {
        int32_t position = 0;
        if (memory_.Read(i, position)) valid |= 1u << i;
    }
    Reply(response, Status::kOk, link::MemoryList{count, static_cast<uint8_t>(valid)});
}

void LinkServer::MemoryRead(const Frame& request, Frame& response) const {
    MemorySlotRequest r{};
    if (!Parse(request, response, r)) return;
    if (r.slot_index >= memory_.SlotCount()) {
        Reply(response, Status::kNotFound);
        return;
    }
    int32_t position = 0;
    const bool valid = memory_.Read(r.slot_index, position);
    Reply(response, Status::kOk, MemoryReadResponse{r.slot_index, uint8_t{valid}, valid ? position : 0});
}

void LinkServer::MemoryWrite(const Frame& request, Frame& response) {
    MemoryWriteRequest r{};
    if (!Parse(request, response, r)) return;
    if (r.slot_index >= memory_.SlotCount()) {
        Reply(response, Status::kNotFound);
        return;
    }
    const bool store_current = r.mode == static_cast<uint8_t>(MemoryWriteMode::kCurrentPosition);
    if (!store_current && r.mode != static_cast<uint8_t>(MemoryWriteMode::kGivenPosition)) {
        Reply(response, Status::kRangeError);
        return;
    }
    const desk::Snapshot s = desk_.GetSnapshot();
    if (!s.position_valid) {  // without it neither the position nor the upper limit means anything
        Reply(response, Status::kCalibrationRequired);
        return;
    }
    int32_t position = r.stored_position;
    if (store_current) {
        if (s.motion != desk::MotionState::kIdle) {
            Reply(response, Status::kInvalidState);
            return;
        }
        // The desk may rest a fraction of a millimetre outside its limits; stored like that, the
        // position could never be recalled.
        position = std::max<int32_t>(0, std::min(s.position, s.upper_limit));
    } else if (position < 0 || position > s.upper_limit) {
        Reply(response, Status::kRangeError);
        return;
    }
    if (!memory_.Write(r.slot_index, position)) {
        Reply(response, Status::kNotFound);
        return;
    }
    Reply(response, Status::kOk, MemoryValidResponse{r.slot_index, 1});
}

void LinkServer::MemoryDelete(const Frame& request, Frame& response) {
    MemorySlotRequest r{};
    if (!Parse(request, response, r)) return;
    if (!memory_.Delete(r.slot_index)) {
        Reply(response, Status::kNotFound);
        return;
    }
    Reply(response, Status::kOk, MemoryValidResponse{r.slot_index, 0});
}

void LinkServer::MemoryRecall(const Frame& request, Frame& response) {
    MemoryRecallRequest r{};
    if (!Parse(request, response, r) || !CheckLease(r.lease_id, response)) return;
    int32_t position = 0;
    if (!memory_.Read(r.slot_index, position)) {
        Reply(response, Status::kNotFound);
        return;
    }
    if (FinishMotion(desk_.MoveTo(Source::kRemote, position, LeaseRemainingMs()), response)) {
        Put(response, MemoryRecallResponse{r.slot_index, position});
    }
}

}  // namespace bekantx::link
