#!/usr/bin/env bash
# Single entry point for every firmware check. From Windows:
#   wsl -d Ubuntu -- bash Firmware/tools/check.sh <command>
# Commands: host [label] | lint | stm32 | pins | all
set -euo pipefail

STM32CUBE_VERSION=v1.6.3
export STM32CUBE_G0_PATH="${STM32CUBE_G0_PATH:-/opt/bekantx/STM32CubeG0}"

FW="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# Build on the Linux file system (fast), one directory per checkout so worktrees do not collide.
BUILD="${BEKANTX_BUILD:-$HOME/bekantx-build}/$(printf '%s' "$FW" | md5sum | cut -c1-10)"
mkdir -p "$BUILD"

configure_host() { cmake -S "$FW/tests" -B "$BUILD/host" -G Ninja -DCMAKE_BUILD_TYPE=Debug >/dev/null; }

host() {
    configure_host
    cmake --build "$BUILD/host"
    if [ $# -gt 0 ]; then
        # Without tests for the label ctest would report success.
        ctest --test-dir "$BUILD/host" --output-on-failure --no-tests=error -L "^$1\$"
    else
        ctest --test-dir "$BUILD/host" --output-on-failure --no-tests=error
    fi
}

lint() {
    configure_host
    cmake --build "$BUILD/host" >/dev/null
    local dirs=()
    for d in common ST/core; do [ -d "$FW/$d" ] && dirs+=("$FW/$d"); done
    local files=("$FW/tests/smoke/all_contracts.cpp")
    if [ ${#dirs[@]} -gt 0 ]; then
        while IFS= read -r f; do files+=("$f"); done < <(find "${dirs[@]}" -name '*.cpp' | sort)
    fi
    echo "clang-tidy: ${#files[@]} files"
    clang-tidy -p "$BUILD/host" --quiet --extra-arg=-Wno-unknown-warning-option "${files[@]}"
    local cpp=("$FW/contracts")
    for d in common ST/core ST/target; do [ -d "$FW/$d" ] && cpp+=("$FW/$d"); done
    echo "cppcheck: ${cpp[*]}"
    cppcheck --std=c17 --std=c++17 --enable=warning,performance,portability --inline-suppr \
        --error-exitcode=1 --quiet --suppress=missingIncludeSystem --suppress=missingInclude --suppress=subtractPointers \
        -I "$FW/contracts/include" "${cpp[@]}"
    echo "lint: OK"
}

stm32() {
    cmake -S "$FW/ST/target" -B "$BUILD/stm32" -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
        -DCMAKE_TOOLCHAIN_FILE="$FW/ST/target/arm-none-eabi.cmake"
    cmake --build "$BUILD/stm32"
    arm-none-eabi-size "$BUILD"/stm32/*.elf
}

pins() { python3 "$FW/ST/target/tools/check_pins.py" "$FW/ST/Bekanntx/Bekanntx.ioc"; }

all() { host; lint; stm32; pins; echo "ALL CHECKS PASSED"; }

cmd="${1:-}"; [ $# -gt 0 ] && shift
case "$cmd" in
    host|lint|stm32|pins|all) "$cmd" "$@" ;;
    *) echo "usage: check.sh host [label] | lint | stm32 | pins | all" >&2
       echo "STM32CubeG0 $STM32CUBE_VERSION" >&2; exit 2 ;;
esac
