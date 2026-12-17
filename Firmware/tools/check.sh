#!/usr/bin/env bash
# Single entry point for every firmware check. From Windows:
#   wsl -d Ubuntu -- bash Firmware/tools/check.sh <command>
# Commands: host [label] | lint | stm32 | pins | esp | all
set -euo pipefail

STM32CUBE_VERSION=v1.6.3
IDF_VERSION=v6.0.3
export STM32CUBE_G0_PATH="${STM32CUBE_G0_PATH:-/opt/bekantx/STM32CubeG0}"
export IDF_PATH="${IDF_PATH:-/opt/bekantx/esp-idf}"
export IDF_TOOLS_PATH="${IDF_TOOLS_PATH:-/opt/bekantx/espressif}"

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
    # Of the ESP firmware only what also compiles on the PC. bekantx_link keeps that part in src/core.
    for f in "$FW"/ESP32C3/BekantX/components/bekantx_mqtt/src/Mqtt{CommandHandler,StatePublisher,Discovery}.cpp \
             "$FW"/ESP32C3/BekantX/components/bekantx_link/src/core/*.cpp; do
        [ -f "$f" ] && files+=("$f")
    done
    echo "clang-tidy: ${#files[@]} files"
    clang-tidy -p "$BUILD/host" --quiet --extra-arg=-Wno-unknown-warning-option "${files[@]}"
    local cpp=("$FW/contracts")
    for d in common ST/core ST/target ESP32C3/BekantX/components; do [ -d "$FW/$d" ] && cpp+=("$FW/$d"); done
    echo "cppcheck: ${cpp[*]}"
    cppcheck --std=c17 --std=c++17 --enable=warning,performance,portability --inline-suppr \
        --error-exitcode=1 --quiet --suppress=missingIncludeSystem --suppress=missingInclude --suppress=subtractPointers \
        '--suppress=syntaxError:*/captive_portal_http.c' \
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

esp() {
    # shellcheck disable=SC1091
    . "$IDF_PATH/export.sh" >/dev/null 2>&1
    cd "$FW/ESP32C3/BekantX"
    # sdkconfig stays in the build directory: it may hold credentials and must not reach the repo.
    idf.py -B "$BUILD/esp" -D SDKCONFIG="$BUILD/esp-sdkconfig" -D IDF_TARGET=esp32c3 build
}

all() { host; lint; stm32; pins; esp; echo "ALL CHECKS PASSED"; }

cmd="${1:-}"; [ $# -gt 0 ] && shift
case "$cmd" in
    host|lint|stm32|pins|esp|all) "$cmd" "$@" ;;
    *) echo "usage: check.sh host [label] | lint | stm32 | pins | esp | all" >&2
       echo "STM32CubeG0 $STM32CUBE_VERSION, ESP-IDF $IDF_VERSION" >&2; exit 2 ;;
esac
