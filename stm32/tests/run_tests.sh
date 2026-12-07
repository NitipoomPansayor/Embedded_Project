#!/usr/bin/env sh
# Host unit tests for the HAL-free STM32 modules (counter, sensor_logic, link, button).
# Needs a native gcc (e.g. MSYS2 ucrt64 on Windows). Run from anywhere: stm32/tests/run_tests.sh
set -e
here="$(cd "$(dirname "$0")" && pwd)"
core="$here/../Core"
out="${TMPDIR:-/tmp}/stm32_unit_tests"
gcc -std=c11 -Wall -Wextra -Werror -Wconversion -Wno-sign-conversion -O1 \
  -I "$core/Inc" -I "$here" \
  "$here"/test_main.c "$here"/test_counter.c "$here"/test_sensor_logic.c "$here"/test_link.c "$here"/test_button.c \
  "$core/Src/counter.c" "$core/Src/sensor_logic.c" "$core/Src/link.c" "$core/Src/button.c" \
  -o "$out"
"$out"
