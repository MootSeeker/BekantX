// Memory positions in RAM, mirrored to the EEPROM in the background.
#pragma once

#include <cstddef>
#include <cstdint>

#include "bekantx/desk_api.hpp"
#include "bekantx/ports.hpp"
#include "bekantx/storage_layout.hpp"

namespace bekantx::storage {

class SettingsStore final : public desk::IMemorySlots {
public:
    static constexpr uint32_t kPageTimeoutMs = 100;  // an EEPROM page takes about 5 ms
    static constexpr uint32_t kRetryDelayMs = 100;
    static constexpr uint8_t kMaxWriteAttempts = 5;
    static constexpr uint8_t kMaxReadAttempts = 3;

    SettingsStore(port::IByteStore& store, port::IClock& clock) : store_(store), clock_(clock) {}

    // Blocking, only at start. False: no valid record, all slots are empty.
    bool Load();
    // Starts at most one page write per call, never blocks.
    void Tick();
    // True once a change could not be stored. Cleared by the next successful write; the next Write()
    // or Delete() tries again.
    bool WriteFailed() const { return write_failed_; }

    uint8_t SlotCount() const override { return kMemorySlotCount; }
    bool Read(uint8_t slot, int32_t& position) const override;
    bool Write(uint8_t slot, int32_t position) override;
    bool Delete(uint8_t slot) override;

private:
    struct Content {
        uint8_t valid_bitmap = 0;
        int32_t slots[kMemorySlotCount] = {};  // 0 in unused slots, so that comparing is enough
    };
    enum class Phase : uint8_t { kIdle, kPageRunning, kRetryWait };

    static bool Same(const Content& a, const Content& b);
    static bool Parse(const uint8_t (&record)[kRecordSize], Content& content, uint16_t& generation);
    bool ReadCopy(uint8_t copy, Content& content, uint16_t& generation);
    void StartRecord();
    void StartPage();
    void FinishRecord();
    void FailAttempt();

    port::IByteStore& store_;
    port::IClock& clock_;

    Content content_;                // what the user sees
    Content stored_;                 // what the active copy holds
    uint8_t active_copy_ = 1;        // the next write goes to the other one
    uint16_t generation_ = 0;        // of the active copy
    bool no_record_found_ = false;
    bool rewrite_ = false;

    Phase phase_ = Phase::kIdle;
    Content writing_;                // content of record_; content_ may change meanwhile
    uint8_t record_[kRecordSize] = {};
    size_t offset_ = 0;
    uint32_t phase_start_ms_ = 0;
    uint8_t failed_attempts_ = 0;
    bool gave_up_ = false;
    bool write_failed_ = false;
};

}  // namespace bekantx::storage
