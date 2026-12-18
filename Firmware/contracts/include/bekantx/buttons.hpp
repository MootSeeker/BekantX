// Key assignment. Derived from the board (SW3..SW8 on BTN_1..BTN_6) and the key labels in
// CAD/src/bekantx_enclosure.py. The board is mounted rotated by 180 degrees, so the numbering runs
// from right to left for the user.
#pragma once

#include <cstdint>

namespace bekantx::ui {

inline constexpr uint8_t kButtonCount = 6;

enum class Key : uint8_t { kDown = 0, kUp = 1, kM4 = 2, kM3 = 3, kM2 = 4, kM1 = 5 };  // value = bit in IButtonPort::ReadRaw()

}  // namespace bekantx::ui
