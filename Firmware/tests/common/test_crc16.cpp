#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "bekantx/crc16.hpp"

using bekantx::Crc16;

TEST_CASE("CRC-16/CCITT-FALSE reference values") {
    const uint8_t check[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(Crc16(check, sizeof check) == 0x29B1);
    CHECK(Crc16(check, 0) == 0xFFFF);
    CHECK(Crc16(nullptr, 0) == 0xFFFF);
}
