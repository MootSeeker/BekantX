// SPI slave side of Docs/inter-controller-protocol.md: checks every request of the ESP32, hands
// permitted ones to the desk controller and queues the answers.
#pragma once

#include <cstddef>
#include <cstdint>

#include "bekantx/desk_api.hpp"
#include "bekantx/link_protocol.hpp"
#include "bekantx/ports.hpp"

namespace bekantx::link {

class LinkServer final {
public:
    static constexpr size_t kResponseQueueSize = 4;
    static constexpr size_t kEventQueueSize = 8;

    LinkServer(desk::IDeskController& desk, desk::IMemorySlots& memory, port::IClock& clock)
        : desk_(desk), memory_(memory), clock_(clock) {}

    // One chip-select period. `rx` holds kTransactionSize bytes if `complete`, otherwise it is ignored.
    void OnTransaction(const uint8_t* rx, bool complete);
    // Frame for the next chip-select period. It is consumed when OnTransaction(.., true) follows.
    void PrepareTx(uint8_t (&tx)[kTransactionSize]);
    // Lease expiry and desk events.
    void Tick();

private:
    // Bounded FIFO. Push() on a full queue drops the oldest entry and returns false.
    template <typename T, size_t N> class Queue {
    public:
        bool Push(const T& value) {
            const bool full = count_ == N;
            if (full) Pop();
            items_[(head_ + count_) % N] = value;
            ++count_;
            return !full;
        }
        void Pop() {
            if (count_ == 0) return;
            head_ = (head_ + 1) % N;
            --count_;
        }
        size_t Size() const { return count_; }
        const T& At(size_t i) const { return items_[(head_ + i) % N]; }

    private:
        T items_[N] = {};
        size_t head_ = 0;
        size_t count_ = 0;
    };
    struct Event {
        EventCode code = EventCode::kStateChanged;
        uint16_t fault_code = 0;
    };
    struct Lease {
        bool active = false;
        bool motion_started = false;  // a motion command was accepted under this lease
        uint16_t id = 0;
        uint32_t timeout_ms = 0;
        uint32_t refreshed_ms = 0;
    };
    enum class Prepared : uint8_t { kNothing, kResponse, kEvent };

    void HandleRequest(const Frame& request);
    bool IsDuplicate(const Frame& request) const;
    void Execute(const Frame& request, Frame& response);
    void CountTransportError();
    void QueueResponse(const Frame& response);
    void RaiseEvent(EventCode code, uint16_t fault_code);

    void ExpireLease();
    void EndLease(desk::StopReason reason);
    uint32_t LeaseRemainingMs() const;
    bool CheckLease(uint16_t id, Frame& response) const;
    // Takes over the result of a motion command; true if the response carries a payload.
    bool FinishMotion(desk::Result result, Frame& response);

    void GetStatusSummary(Frame& response) const;
    void GetExtendedStatus(Frame& response) const;
    void AcquireLease(const Frame& request, Frame& response);
    void Keepalive(const Frame& request, Frame& response);
    void ReleaseLease(const Frame& request, Frame& response);
    void Move(const Frame& request, Frame& response);
    void Stop(const Frame& request, Frame& response);
    void MoveToPosition(const Frame& request, Frame& response);
    void StartCalibration(const Frame& request, Frame& response);
    void MemoryList(Frame& response) const;
    void MemoryRead(const Frame& request, Frame& response) const;
    void MemoryWrite(const Frame& request, Frame& response);
    void MemoryDelete(const Frame& request, Frame& response);
    void MemoryRecall(const Frame& request, Frame& response);

    desk::IDeskController& desk_;
    desk::IMemorySlots& memory_;
    port::IClock& clock_;

    // Separate queues, so that no number of events can push out a response.
    Queue<Frame, kResponseQueueSize> responses_;
    Queue<Event, kEventQueueSize> events_;
    Prepared prepared_ = Prepared::kNothing;

    Lease lease_;
    uint16_t last_lease_id_ = 0;

    bool cache_valid_ = false;
    Frame cached_request_;
    Frame cached_response_;

    uint16_t transport_errors_ = 0;
    uint16_t event_counter_ = 0;
    uint16_t last_event_code_ = 0;
};

}  // namespace bekantx::link
