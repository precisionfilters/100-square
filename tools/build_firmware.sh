#!/bin/bash
# Build Pico firmware with the real Pico SDK: bash tools/build_firmware.sh [board...]
# (default: every board with firmware). Each board's .uf2 lands in
# <board>/firmware/build/ (git ignores it).
#
# Expects the SDK and tools under PICO_HOME (default ~/.pico-sdk), as set up
# on 2026-12-05:
#   sdk/2.3.1                  git clone -b 2.3.1 --recurse-submodules pico-sdk
#   toolchain/14_3_Rel1        Arm GNU Toolchain 14.3.Rel1 (mingw-w64, arm-none-eabi)
#   tools/2.3.1/pioasm         pico-sdk-tools-2.3.1-x64-win.zip
#   picotool/2.3.1/picotool    picotool-2.3.1-x64-win.zip
# CMake and Ninja come from the CMake install. Stay on GCC 14: GCC 15 makes C23
# the default.
#
# ipfind1 builds for the W6100-EVB-Pico2; IPFIND_CHIP=W5500 bash
# tools/build_firmware.sh ipfind1 builds it for the W5500-EVB-Pico2 instead
# (CMake remembers the choice until it's given again).
set -u
PICO_HOME=${PICO_HOME:-$HOME/.pico-sdk}
SDK=${SDK_VER:-2.3.1}
TC=${TC_VER:-14_3_Rel1}
HERE=$(cd "$(dirname "$0")/.." && pwd)
export PATH="$PICO_HOME/toolchain/$TC/bin:$PATH"
BOARDS=${*:-"io16 tc4 ui2 bat1 ac2 dc3 fresh2 level16 gpib1 ipfind1"}
FAIL=""
for b in $BOARDS; do
  echo "=== $b"
  cd "$HERE/$b/firmware" || { FAIL="$FAIL $b"; continue; }
  mkdir -p build
  EXTRA=""
  if [ "$b" = ipfind1 ] && [ -n "${IPFIND_CHIP:-}" ]; then EXTRA="-DIPFIND_CHIP=$IPFIND_CHIP"; fi
  if ! cmake -B build -G Ninja $EXTRA         -DPICO_SDK_PATH="$PICO_HOME/sdk/$SDK"         -DPICO_TOOLCHAIN_PATH="$PICO_HOME/toolchain/$TC"         -Dpioasm_DIR="$PICO_HOME/tools/$SDK/pioasm"         -Dpicotool_DIR="$PICO_HOME/picotool/$SDK/picotool" > build/cmake.log 2>&1; then
    tail -20 build/cmake.log; FAIL="$FAIL $b"; continue
  fi
  cmake --build build > build/build.log 2>&1
  ok=$?
  grep -E "warning|error|FAILED" build/build.log
  if [ $ok -eq 0 ] && [ -f "build/$b.uf2" ]; then
    arm-none-eabi-size "build/$b.elf" | tail -1
  else
    FAIL="$FAIL $b"
  fi
done
echo "FAILURES:${FAIL:- none}"
