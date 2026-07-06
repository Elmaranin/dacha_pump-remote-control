#!/usr/bin/env bash
# Build the receiver + both transmitter firmware images with the verified-working
# toolchain/SDK/kernel paths. Override any of these by exporting them first.
#
# Field-transmitter build mode (affects transmitter.uf2 only):
#   ./build.sh                 prod (default)
#   DEV=1 ./build.sh           dev: on-board LED mirrors status
#   DEV=1 DEBUG=1 ./build.sh   dev + waited USB serial at boot
# DEV/DEBUG are passed to CMake explicitly each run, so switching modes doesn't
# need a clean build dir.
set -euo pipefail

export PICO_SDK_PATH="${PICO_SDK_PATH:-$HOME/.pico-sdk/sdk/2.2.0}"
export FREERTOS_KERNEL_PATH="${FREERTOS_KERNEL_PATH:-$HOME/work/diy/rp2350/FreeRTOS-Kernel}"
export PICO_TOOLCHAIN_PATH="${PICO_TOOLCHAIN_PATH:-/Applications/ArmGNUToolchain/13.2.Rel1/arm-none-eabi}"

tx_mode="prod"
[ "${DEV:-0}" = "1" ] && tx_mode="dev"
[ "${DEV:-0}" = "1" ] && [ "${DEBUG:-0}" = "1" ] && tx_mode="dev+debug"

cd "$(dirname "$0")"
mkdir -p build
cd build
cmake -G Ninja .. -DDEV="${DEV:-0}" -DDEBUG="${DEBUG:-0}" "$@"
ninja

echo
echo "Built:"
echo "  $(pwd)/receiver.uf2             -> RP2350-Zero (pump receiver, USB serial logs)"
echo "  $(pwd)/transmitter.uf2          -> RP2350-Zero field handheld (button + 2x WS2812, battery) [${tx_mode}]"
echo "  $(pwd)/transmitter-dev-lcd.uf2  -> Waveshare RP2350-LCD-1.47-A bench handheld (ST7789 LCD)"
echo "  $(pwd)/transmitter-lp.uf2       -> RP2350-Zero field handheld, LOW-POWER (single-core FreeRTOS + tickless)"
echo "Flash: hold BOOTSEL, plug in USB, copy the matching .uf2 onto the RP2350 drive."
