#include "storage/settings_store.hpp"

#include <algorithm>
#include <iterator>

#include "bekantx/link_codec.hpp"

namespace bekantx::storage {
namespace {

constexpr uint8_t kAllSlots = (1u << kMemorySlotCount) - 1u;

void StoreLe(uint8_t* out, uint32_t value, size_t bytes) {
    for (size_t i = 0; i < bytes; ++i) out[i] = static_cast<uint8_t>((value >> (8u * i)) & 0xFFu);
}

uint32_t LoadLe(const uint8_t* in, size_t bytes) {
    uint32_t value = 0;
    for (size_t i = 0; i < bytes; ++i) value |= static_cast<uint32_t>(in[i]) << (8u * i);
    return value;
}

// The generation counter wraps, so "newer" is the sign of the difference.
bool IsNewer(uint16_t a, uint16_t b) {
    const auto difference = static_cast<uint16_t>(a - b);
    return difference != 0 && difference < 0x8000u;
}

}  // namespace

bool SettingsStore::Same(const Content& a, const Content& b) {
    return a.valid_bitmap == b.valid_bitmap && std::equal(std::begin(a.slots), std::end(a.slots), std::begin(b.slots));
}

bool SettingsStore::Parse(const uint8_t (&record)[kRecordSize], Content& content, uint16_t& generation) {
    if (LoadLe(record + kOffMagic, 2) != kMagic || record[kOffVersion] != kLayoutVersion) return false;
    if (LoadLe(record + kOffCrc, 2) != link::Crc16(record, kOffCrc)) return false;
    generation = static_cast<uint16_t>(LoadLe(record + kOffGeneration, 2));
    content = Content{};
    content.valid_bitmap = record[kOffValidBitmap] & kAllSlots;
    for (size_t i = 0; i < kMemorySlotCount; ++i) {
        if ((content.valid_bitmap & (1u << i)) == 0) continue;
        content.slots[i] = static_cast<int32_t>(LoadLe(record + kOffSlots + 4 * i, 4));
    }
    return true;
}

bool SettingsStore::ReadCopy(uint8_t copy, Content& content, uint16_t& generation) {
    // A disturbed transfer must not look like lost data.
    for (uint8_t attempt = 0; attempt < kMaxReadAttempts; ++attempt) {
        uint8_t record[kRecordSize] = {};
        if (store_.Read(kRecordAddress[copy], record, sizeof record) && Parse(record, content, generation)) return true;
    }
    return false;
}

bool SettingsStore::Load() {
    Content content[2];
    uint16_t generation[2] = {0, 0};
    const bool valid[2] = {ReadCopy(0, content[0], generation[0]), ReadCopy(1, content[1], generation[1])};

    phase_ = Phase::kIdle;
    failed_attempts_ = 0;
    gave_up_ = false;
    write_failed_ = false;
    rewrite_ = false;
    no_record_found_ = !valid[0] && !valid[1];
    if (no_record_found_) {
        content_ = stored_ = Content{};
        generation_ = 0;
        active_copy_ = 1;
        return false;
    }
    active_copy_ = valid[1] && (!valid[0] || IsNewer(generation[1], generation[0])) ? 1 : 0;
    content_ = stored_ = content[active_copy_];
    generation_ = generation[active_copy_];
    return true;
}

bool SettingsStore::Read(uint8_t slot, int32_t& position) const {
    if (slot >= kMemorySlotCount || (content_.valid_bitmap & (1u << slot)) == 0) return false;
    position = content_.slots[slot];
    return true;
}

bool SettingsStore::Write(uint8_t slot, int32_t position) {
    if (slot >= kMemorySlotCount) return false;
    content_.valid_bitmap = static_cast<uint8_t>(content_.valid_bitmap | (1u << slot));
    content_.slots[slot] = position;
    gave_up_ = false;
    return true;
}

bool SettingsStore::Delete(uint8_t slot) {
    if (slot >= kMemorySlotCount) return false;
    content_.valid_bitmap = static_cast<uint8_t>(content_.valid_bitmap & ~(1u << slot));
    content_.slots[slot] = 0;
    gave_up_ = false;
    return true;
}

void SettingsStore::Tick() {
    switch (phase_) {
        case Phase::kIdle:
            if (gave_up_ || (Same(content_, stored_) && !rewrite_)) return;
            failed_attempts_ = 0;
            StartRecord();
            return;
        case Phase::kPageRunning:
            if (store_.Busy()) {
                if (clock_.NowMs() - phase_start_ms_ >= kPageTimeoutMs) FailAttempt();
                return;
            }
            if (store_.TakeError()) {
                FailAttempt();
                return;
            }
            offset_ += kPageSize;
            if (offset_ < kRecordSize) {
                StartPage();
            } else {
                FinishRecord();
            }
            return;
        case Phase::kRetryWait:
            if (clock_.NowMs() - phase_start_ms_ >= kRetryDelayMs) StartRecord();
            return;
    }
}

void SettingsStore::StartRecord() {
    writing_ = content_;
    std::fill(std::begin(record_), std::end(record_), uint8_t{0});
    StoreLe(record_ + kOffMagic, kMagic, 2);
    record_[kOffVersion] = kLayoutVersion;
    record_[kOffValidBitmap] = writing_.valid_bitmap;
    StoreLe(record_ + kOffGeneration, generation_ + 1u, 2);
    for (size_t i = 0; i < kMemorySlotCount; ++i) {
        StoreLe(record_ + kOffSlots + 4 * i, static_cast<uint32_t>(writing_.slots[i]), 4);
    }
    StoreLe(record_ + kOffCrc, link::Crc16(record_, kOffCrc), 2);

    (void)store_.TakeError();  // may still report a write that was given up after a timeout
    offset_ = 0;
    StartPage();
}

void SettingsStore::StartPage() {
    // Ascending order, so the page with the CRC comes last.
    const auto address = static_cast<uint8_t>(kRecordAddress[active_copy_ ^ 1u] + offset_);
    if (!store_.StartWrite(address, record_ + offset_, kPageSize)) {
        FailAttempt();
        return;
    }
    phase_ = Phase::kPageRunning;
    phase_start_ms_ = clock_.NowMs();
}

void SettingsStore::FinishRecord() {
    stored_ = writing_;
    active_copy_ ^= 1u;
    ++generation_;
    write_failed_ = false;
    // If both copies were unreadable at start, the other one may still hold an intact record with a
    // higher generation, which would win at the next start. Overwrite it as well.
    rewrite_ = no_record_found_;
    no_record_found_ = false;
    phase_ = Phase::kIdle;
}

void SettingsStore::FailAttempt() {
    if (++failed_attempts_ >= kMaxWriteAttempts) {
        write_failed_ = true;
        gave_up_ = true;
        phase_ = Phase::kIdle;
        return;
    }
    phase_ = Phase::kRetryWait;
    phase_start_ms_ = clock_.NowMs();
}

}  // namespace bekantx::storage
