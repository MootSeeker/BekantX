// Compiles every contract header and checks the invariants other packages rely on.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "bekantx/buttons.hpp"
#include "bekantx/config.hpp"
#include "bekantx/desk_api.hpp"
#include "bekantx/link_codec.hpp"
#include "bekantx/link_protocol.hpp"
#include "bekantx/ports.hpp"
#include "bekantx/storage_layout.hpp"

using namespace bekantx;

TEST_CASE("link frame limits match the protocol document") {
    CHECK(link::kMaxPayloadSize == 54);
    CHECK(link::kTransactionSize == link::kMaxFrameSize);
    CHECK(link::kWireSize<link::ExtendedStatus> <= link::kMaxPayloadSize);
}

TEST_CASE("storage record fits the EEPROM and does not overlap") {
    CHECK(storage::kRecordAddress[1] + storage::kRecordSize == 128);
    CHECK(storage::kOffSlots + 4 * storage::kMemorySlotCount == storage::kOffReserved);
    CHECK(storage::kOffCrc + 2 == storage::kRecordSize);
    CHECK(storage::kRecordSize % storage::kPageSize == 0);
}

TEST_CASE("the slow approach starts outside the target tolerance") {
    const desk::DeskConfig c;
    CHECK(c.slow_distance_raw > c.target_tolerance_0_1mm * c.raw_per_mm / 10);
}
