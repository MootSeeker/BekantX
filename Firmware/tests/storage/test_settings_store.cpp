// Memory positions against a simulated 24FC01, including power loss at every byte of a write.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>
#include <vector>

#include "bekantx/link_codec.hpp"
#include "storage/settings_store.hpp"

using namespace bekantx;
using storage::SettingsStore;

namespace {

using Memory = std::array<uint8_t, 128>;
using Slots = std::array<std::optional<int32_t>, 4>;

class FakeClock final : public port::IClock {
public:
    uint32_t NowMs() const override { return now; }
    uint32_t now = 0;
};

class FakeEeprom final : public port::IByteStore {
public:
    enum class Torn { kOldBytes, kErased, kGarbage };  // rest of the page when the power fails

    FakeEeprom() { mem.fill(0xFF); }
    explicit FakeEeprom(const Memory& m) : mem(m) {}

    bool Read(uint8_t address, uint8_t* out, size_t len) override {
        ++reads;
        if (failing_reads > 0) {
            --failing_reads;
            return false;
        }
        REQUIRE(address + len <= mem.size());
        std::copy_n(mem.begin() + address, len, out);
        return true;
    }
    bool StartWrite(uint8_t address, const uint8_t* data, size_t len) override {
        ++start_calls;
        if (Busy() || refuse_start) return false;
        REQUIRE(len > 0);
        REQUIRE(address + len <= mem.size());
        REQUIRE(address / storage::kPageSize == (address + len - 1) / storage::kPageSize);
        pages.push_back(address);
        if (failing_writes > 0) {
            --failing_writes;
            error = true;
            return true;
        }
        for (size_t i = 0; i < len; ++i) {
            if (power_left == 0) {
                Tear(address, i, len);
                dead = true;
                return true;
            }
            if (power_left > 0) --power_left;
            mem[address + i] = data[i];
        }
        busy_polls = polls_per_page;
        return true;
    }
    bool Busy() override {
        if (dead || stuck) return true;
        if (busy_polls == 0) return false;
        --busy_polls;
        return true;
    }
    bool TakeError() override {
        const bool e = error;
        error = false;
        return e;
    }

    Memory mem{};
    std::vector<uint8_t> pages;
    int start_calls = 0;
    int reads = 0;
    int failing_reads = 0;
    int failing_writes = 0;
    int polls_per_page = 0;
    int power_left = -1;  // bytes until the power fails, -1: never
    Torn torn = Torn::kOldBytes;
    bool refuse_start = false;
    bool stuck = false;
    bool dead = false;

private:
    void Tear(uint8_t address, size_t from, size_t len) {
        for (size_t i = from; i < len; ++i) {
            if (torn == Torn::kErased) mem[address + i] = 0xFF;
            if (torn == Torn::kGarbage) mem[address + i] = static_cast<uint8_t>(0x5A + 37 * i);
        }
    }
    int busy_polls = 0;
    bool error = false;
};

Slots All(const SettingsStore& store) {
    Slots out;
    for (uint8_t i = 0; i < 4; ++i) {
        int32_t v = 0;
        if (store.Read(i, v)) out[i] = v;
    }
    return out;
}

void Set(SettingsStore& store, const Slots& slots) {
    for (uint8_t i = 0; i < 4; ++i) REQUIRE((slots[i] ? store.Write(i, *slots[i]) : store.Delete(i)));
}

void Run(SettingsStore& store, FakeClock& clock, int ms = 2000) {
    for (int i = 0; i < ms; ++i) {
        ++clock.now;
        store.Tick();
    }
}

struct Loaded {
    bool ok;
    Slots slots;
};
Loaded Reload(const Memory& mem) {
    FakeEeprom eeprom(mem);
    FakeClock clock;
    SettingsStore store(eeprom, clock);
    const bool ok = store.Load();
    return {ok, All(store)};
}

// A record built independently of the store.
std::array<uint8_t, 64> Record(uint16_t generation, int32_t slot0, uint8_t version = 1, uint16_t magic = 0xBE4A) {
    std::array<uint8_t, 64> r{};
    r[0] = static_cast<uint8_t>(magic & 0xFF);
    r[1] = static_cast<uint8_t>(magic >> 8);
    r[2] = version;
    r[3] = 0x01;
    r[4] = static_cast<uint8_t>(generation & 0xFF);
    r[5] = static_cast<uint8_t>(generation >> 8);
    for (size_t i = 0; i < 4; ++i) r[8 + i] = static_cast<uint8_t>((static_cast<uint32_t>(slot0) >> (8 * i)) & 0xFF);
    const uint16_t crc = link::Crc16(r.data(), 62);
    r[62] = static_cast<uint8_t>(crc & 0xFF);
    r[63] = static_cast<uint8_t>(crc >> 8);
    return r;
}

Memory Image(const std::array<uint8_t, 64>& copy0, const std::array<uint8_t, 64>& copy1) {
    Memory m{};
    std::copy(copy0.begin(), copy0.end(), m.begin());
    std::copy(copy1.begin(), copy1.end(), m.begin() + 64);
    return m;
}

const Slots kEmpty{};

}  // namespace

TEST_CASE("the first record matches the documented layout byte by byte") {
    FakeEeprom eeprom;
    FakeClock clock;
    SettingsStore store(eeprom, clock);
    CHECK_FALSE(store.Load());
    CHECK(store.SlotCount() == 4);
    CHECK(All(store) == kEmpty);
    REQUIRE(store.Write(0, 4500));
    REQUIRE(store.Write(3, 0x01020304));
    for (int i = 0; i < 9; ++i) store.Tick();  // one page per tick, then the end of the last page

    // CRC from Python: binascii.crc_hqx(record[:62], 0xFFFF).
    std::array<uint8_t, 64> expected{0x4A, 0xBE, 0x01, 0x09, 0x01, 0x00, 0x00, 0x00, 0x94, 0x11, 0x00, 0x00,
                                     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x03, 0x02, 0x01};
    expected[62] = 0xBA;
    expected[63] = 0x0A;
    CHECK(std::equal(expected.begin(), expected.end(), eeprom.mem.begin()));
    CHECK(eeprom.pages == std::vector<uint8_t>{0, 8, 16, 24, 32, 40, 48, 56});
}

TEST_CASE("positions survive a restart, the copies alternate") {
    Memory mem;
    mem.fill(0xFF);
    Slots want;
    for (int i = 0; i < 20; ++i) {
        FakeEeprom eeprom(mem);
        eeprom.polls_per_page = 5;
        FakeClock clock;
        SettingsStore store(eeprom, clock);
        CHECK(store.Load() == (i > 0));
        CHECK(All(store) == want);
        const auto slot = static_cast<uint8_t>(i % 4);
        // Extreme values, deletions and ordinary positions.
        if (i % 7 == 3) want[slot] = std::nullopt;
        else want[slot] = i == 5 ? INT32_MIN : i == 6 ? INT32_MAX : 100 * i + 1;
        Set(store, want);
        Run(store, clock);
        if (i > 0 && !eeprom.pages.empty()) {
            // Only the copy that was not in use has been written.
            const size_t untouched = eeprom.pages.front() >= 64 ? 0 : 64;
            CHECK(eeprom.pages.size() == 8);
            CHECK(std::equal(mem.begin() + static_cast<long>(untouched), mem.begin() + static_cast<long>(untouched) + 64,
                             eeprom.mem.begin() + static_cast<long>(untouched)));
        }
        mem = eeprom.mem;
    }
}

TEST_CASE("slots that do not exist are refused") {
    FakeEeprom eeprom;
    FakeClock clock;
    SettingsStore store(eeprom, clock);
    store.Load();
    for (int slot = 4; slot <= 255; ++slot) {
        int32_t v = 77;
        CHECK_FALSE(store.Read(static_cast<uint8_t>(slot), v));
        CHECK_FALSE(store.Write(static_cast<uint8_t>(slot), 1));
        CHECK_FALSE(store.Delete(static_cast<uint8_t>(slot)));
        CHECK(v == 77);
    }
    Run(store, clock);
    CHECK(eeprom.start_calls == 0);
}

TEST_CASE("the newer valid copy wins, also when the generation wraps") {
    struct Case { uint16_t gen0, gen1; int32_t expected; };
    for (const Case c : {Case{1, 2, 222}, Case{2, 1, 111}, Case{0xFFFF, 0, 222}, Case{0, 0xFFFF, 111},
                         Case{0xFFF0, 5, 222}, Case{5, 0xFFF0, 111}, Case{0x7FFF, 0x8000, 222}}) {
        CAPTURE(c.gen0);
        const Loaded l = Reload(Image(Record(c.gen0, 111), Record(c.gen1, 222)));
        CHECK(l.ok);
        CHECK(l.slots[0] == c.expected);
    }
    // The next write continues the sequence across the wrap and replaces the older copy.
    FakeEeprom eeprom(Image(Record(0xFFFF, 111), Record(0xFFFE, 222)));
    FakeClock clock;
    SettingsStore store(eeprom, clock);
    REQUIRE(store.Load());
    store.Write(0, 333);
    Run(store, clock);
    CHECK(eeprom.pages.front() == 64);
    CHECK(eeprom.mem[64 + 4] == 0);
    CHECK(eeprom.mem[64 + 5] == 0);
    CHECK(Reload(eeprom.mem).slots[0] == 333);
}

TEST_CASE("a damaged copy is ignored, two damaged copies give the defaults") {
    const Memory good = Image(Record(7, 111), Record(8, 222));
    for (size_t byte = 0; byte < 64; ++byte) {
        for (int bit = 0; bit < 8; ++bit) {
            CAPTURE(byte);
            CAPTURE(bit);
            const auto flip = static_cast<uint8_t>(1 << bit);
            Memory newest_bad = good;
            newest_bad[64 + byte] ^= flip;
            const Loaded one = Reload(newest_bad);
            CHECK(one.ok);
            CHECK(one.slots[0] == 111);
            newest_bad[byte] ^= flip;
            const Loaded none = Reload(newest_bad);
            CHECK_FALSE(none.ok);
            CHECK(none.slots == kEmpty);
        }
    }
    Memory zero{};
    CHECK_FALSE(Reload(zero).ok);
    // Correct CRC, but a layout this firmware does not know.
    CHECK_FALSE(Reload(Image(Record(1, 1, 2), Record(2, 1, 0))).ok);
    CHECK_FALSE(Reload(Image(Record(1, 1, 1, 0xBE4B), Record(2, 1, 1, 0x0000))).ok);
}

TEST_CASE("nothing is written when nothing changed") {
    FakeEeprom eeprom(Image(Record(7, 111), Record(6, 222)));
    FakeClock clock;
    SettingsStore store(eeprom, clock);
    REQUIRE(store.Load());
    Run(store, clock);
    store.Write(0, 111);  // same value
    Run(store, clock);
    store.Delete(2);  // was empty
    Run(store, clock);
    store.Write(1, 5);  // changed and changed back
    store.Delete(1);
    Run(store, clock);
    CHECK(eeprom.start_calls == 0);
    store.Write(0, 112);
    Run(store, clock);
    CHECK(eeprom.start_calls == 8);
}

TEST_CASE("power loss at every byte of a write leaves the old or the new positions") {
    const Slots before{1000, 2000, std::nullopt, 4000};
    const Slots after{-1, 2222, 3333, std::nullopt};
    int old_seen = 0;
    int new_seen = 0;
    // The interrupted write goes to copy 1 in the first round and to copy 0 in the second.
    for (int round = 0; round < 2; ++round) {
        Memory start;
        {
            FakeEeprom eeprom;
            FakeClock clock;
            SettingsStore store(eeprom, clock);
            store.Load();
            Set(store, {1, 2, 3, 4});
            Run(store, clock);  // both copies, see the test for unreadable copies
            if (round == 1) {
                Set(store, {5, 6, 7, 8});
                Run(store, clock);
            }
            Set(store, before);
            Run(store, clock);
            start = eeprom.mem;
        }
        REQUIRE(Reload(start).slots == before);
        for (int budget = 0; budget <= 64; ++budget) {
            for (const auto torn : {FakeEeprom::Torn::kOldBytes, FakeEeprom::Torn::kErased, FakeEeprom::Torn::kGarbage}) {
                CAPTURE(round);
                CAPTURE(budget);
                CAPTURE(static_cast<int>(torn));
                FakeEeprom eeprom(start);
                eeprom.power_left = budget;
                eeprom.torn = torn;
                FakeClock clock;
                SettingsStore store(eeprom, clock);
                REQUIRE(store.Load());
                Set(store, after);
                Run(store, clock, 20);
                REQUIRE(eeprom.dead == (budget < 64));

                const Loaded l = Reload(eeprom.mem);
                CHECK(l.ok);
                CHECK((l.slots == before || l.slots == after));
                if (l.slots == before) ++old_seen;
                if (l.slots == after) ++new_seen;
                if (budget == 64) CHECK(l.slots == after);

                // Storing works again after the restart.
                FakeEeprom again(eeprom.mem);
                SettingsStore next(again, clock);
                REQUIRE(next.Load());
                Set(next, {9, 8, 7, 6});
                Run(next, clock);
                CHECK(Reload(again.mem).slots == Slots{9, 8, 7, 6});
            }
        }
    }
    CHECK(old_seen > 300);
    CHECK(new_seen >= 6);
}

TEST_CASE("power loss during the very first write leaves the defaults or the new positions") {
    for (int budget = 0; budget <= 128; ++budget) {
        CAPTURE(budget);
        FakeEeprom eeprom;
        eeprom.power_left = budget;
        FakeClock clock;
        SettingsStore store(eeprom, clock);
        store.Load();
        store.Write(1, 1234);
        Run(store, clock, 40);
        const Loaded l = Reload(eeprom.mem);
        CHECK(l.ok == (budget >= 64));
        CHECK(l.slots == (budget >= 64 ? Slots{std::nullopt, 1234, std::nullopt, std::nullopt} : kEmpty));
    }
}

TEST_CASE("a change during a running write is not lost") {
    for (int tick = 0; tick <= 40; ++tick) {
        CAPTURE(tick);
        FakeEeprom eeprom(Image(Record(7, 111), Record(6, 222)));
        eeprom.polls_per_page = 3;
        FakeClock clock;
        SettingsStore store(eeprom, clock);
        REQUIRE(store.Load());
        store.Write(0, 1);
        store.Write(1, 1);
        Run(store, clock, tick);
        store.Write(1, 2);
        store.Write(2, 3);
        Run(store, clock);
        CHECK(Reload(eeprom.mem).slots == Slots{1, 2, 3, std::nullopt});

        // Back to the value the EEPROM held before the write started.
        store.Write(0, 5);
        Run(store, clock, tick);
        store.Write(0, 1);
        Run(store, clock);
        CHECK(Reload(eeprom.mem).slots == Slots{1, 2, 3, std::nullopt});
    }
}

TEST_CASE("failed writes are repeated a limited number of times") {
    FakeEeprom eeprom(Image(Record(7, 111), Record(6, 222)));
    FakeClock clock;
    clock.now = UINT32_MAX - 150;  // the retry delays run across the wrap of the clock
    SettingsStore store(eeprom, clock);
    REQUIRE(store.Load());

    SUBCASE("success in the last attempt") {
        eeprom.failing_writes = SettingsStore::kMaxWriteAttempts - 1;
        store.Write(0, 5);
        Run(store, clock);
        CHECK_FALSE(store.WriteFailed());
        CHECK(Reload(eeprom.mem).slots[0] == 5);
    }
    SUBCASE("errors, then a later change works again") {
        eeprom.failing_writes = 1000;
        store.Write(0, 5);
        CHECK_FALSE(store.WriteFailed());
        Run(store, clock);
        CHECK(store.WriteFailed());
        CHECK(eeprom.start_calls == SettingsStore::kMaxWriteAttempts);
        CHECK(All(store)[0] == 5);                // still usable until the power goes
        CHECK(Reload(eeprom.mem).slots[0] == 111);  // the good copy was never touched
        Run(store, clock);
        CHECK(eeprom.start_calls == SettingsStore::kMaxWriteAttempts);

        eeprom.failing_writes = 0;
        store.Write(0, 5);  // the user stores the same position once more
        Run(store, clock);
        CHECK_FALSE(store.WriteFailed());
        CHECK(Reload(eeprom.mem).slots[0] == 5);
    }
    SUBCASE("a write that never ends") {
        eeprom.stuck = true;
        store.Write(0, 5);
        Run(store, clock);
        CHECK(store.WriteFailed());
        CHECK(eeprom.start_calls == SettingsStore::kMaxWriteAttempts);
    }
    SUBCASE("a page that never ends, then a later change works again") {
        store.Write(0, 5);
        Run(store, clock, 3);
        REQUIRE(eeprom.start_calls > 0);
        eeprom.stuck = true;
        Run(store, clock);
        CHECK(store.WriteFailed());
        eeprom.stuck = false;
        store.Write(0, 6);
        Run(store, clock);
        CHECK_FALSE(store.WriteFailed());
        CHECK(Reload(eeprom.mem).slots[0] == 6);
    }
    SUBCASE("a store that hangs in the middle and recovers") {
        store.Write(0, 5);
        Run(store, clock, 3);
        eeprom.stuck = true;
        Run(store, clock, 150);
        eeprom.stuck = false;
        Run(store, clock);
        CHECK_FALSE(store.WriteFailed());
        CHECK(Reload(eeprom.mem).slots[0] == 5);
    }
    SUBCASE("a store that refuses every write") {
        eeprom.refuse_start = true;
        store.Write(0, 5);
        Run(store, clock);
        CHECK(store.WriteFailed());
        CHECK(eeprom.start_calls == SettingsStore::kMaxWriteAttempts);
    }
}

TEST_CASE("a disturbed read is repeated") {
    for (int failing = 0; failing < SettingsStore::kMaxReadAttempts; ++failing) {
        FakeEeprom eeprom(Image(Record(8, 111), Record(7, 222)));
        eeprom.failing_reads = failing;
        FakeClock clock;
        SettingsStore store(eeprom, clock);
        CHECK(store.Load());
        CHECK(All(store)[0] == 111);
    }
}

TEST_CASE("a record that was unreadable at start does not come back later") {
    FakeEeprom eeprom(Image(Record(900, 111), Record(901, 222)));
    eeprom.failing_reads = 1000;
    FakeClock clock;
    SettingsStore store(eeprom, clock);
    CHECK_FALSE(store.Load());
    CHECK(eeprom.reads == 2 * SettingsStore::kMaxReadAttempts);
    Run(store, clock);
    CHECK(eeprom.start_calls == 0);  // reading failed, so nothing is destroyed without a reason
    store.Write(0, 5);
    Run(store, clock);
    CHECK(eeprom.start_calls == 16);
    CHECK(Reload(eeprom.mem).slots[0] == 5);
}
