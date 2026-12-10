#!/bin/bash

# Usage:
#   ./build.sh -c <pin>      Build a .hex suitable for flashing to real hardware
#   ./build.sh -c <pin> -s   Build a .hex suitable for SimulIDE simulation
#
# <pin> is the SD card's chip-select pin as a port letter and bit,
# e.g. E6 for PE6.
#
# Links across four libraries: SDStorage, StreamableDTO, TestTool, and
# BareMetalHAL. Source discovery/linking mirrors arduino-cli's own
# approach: every source file under a library's src/ is compiled,
# archived into a static library, and the linker pulls in only what
# main() actually references.
#
# BareMetalHAL's avr/ contains both C++ (HAL headers/.cpp) and plain C
# (the vendored FatFs ff.c/ffunicode.c) sources, so unlike this repo's
# archives, that one is compiled with both avr-g++ (.cpp) and avr-gcc
# (.c).
#
# SimulIDE cannot simulate an SD card, so -s still produces a hex but
# it is not a substitute for real-hardware verification (see the
# entry point's own comment).

set -euo pipefail

SIM_MODE=false
CS_PIN=""
while getopts "sc:" opt; do
  case $opt in
    s) SIM_MODE=true ;;
    c) CS_PIN="$OPTARG" ;;
    *) exit 1 ;;
  esac
done

if [[ ! "$CS_PIN" =~ ^[A-HJ-L][0-7]$ ]]; then
  echo "ERROR: pass the SD card's chip-select pin with -c <port><bit>, e.g. -c E6 for PE6" >&2
  exit 1
fi

find_avr_tool() {
  local tool="$1"
  local found

  if command -v "$tool" >/dev/null 2>&1; then
    command -v "$tool"
    return
  fi

  local search_roots=(
    "$HOME/Library/Arduino15/packages/arduino/tools/avr-gcc"   # macOS
    "$HOME/.arduino15/packages/arduino/tools/avr-gcc"          # Linux
    "$HOME/.platformio/packages/toolchain-atmelavr"
    "/opt/homebrew/opt/avr-gcc"
    "/opt/homebrew/Cellar/avr-gcc"
    "/usr/local/opt/avr-gcc"
    "/usr/local/Cellar/avr-gcc"
    "/opt/local"
    "/usr/local/avr"
    "/opt/avr"
    "/usr/avr"
  )

  for root in "${search_roots[@]}"; do
    found=$(find "$root" -name "$tool" -type f 2>/dev/null | sort -V | tail -1)
    if [ -n "$found" ]; then echo "$found"; return; fi
  done

  echo "ERROR: $tool not found on PATH or in any of the usual install locations (Arduino15, PlatformIO, Homebrew, MacPorts, /usr/local/avr, /opt/avr, /usr/avr)" >&2
  exit 1
}

AVRGXX="$(find_avr_tool avr-g++)"
AVRGCC="$(find_avr_tool avr-gcc)"
AVRAR="$(find_avr_tool avr-ar)"
AVROBJCOPY="$(find_avr_tool avr-objcopy)"
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$DIR/build"
OBJ_DIR="$BUILD_DIR/obj"

BAREMETALHAL_SRC="${BAREMETALHAL_SRC:-$HOME/Arduino/libraries/BareMetalHAL/src}"
if [ ! -f "$BAREMETALHAL_SRC/BareMetalHAL.h" ]; then
  echo "ERROR: BareMetalHAL.h not found under $BAREMETALHAL_SRC - set BAREMETALHAL_SRC to its src/ directory" >&2
  exit 1
fi
if [ ! -d "$BAREMETALHAL_SRC/avr" ]; then
  echo "ERROR: $BAREMETALHAL_SRC/avr not found - this build targets the avr HAL implementation" >&2
  exit 1
fi

STREAMABLEDTO_SRC="${STREAMABLEDTO_SRC:-$HOME/Arduino/libraries/StreamableDTO/src}"
if [ ! -f "$STREAMABLEDTO_SRC/StreamableDTO.h" ]; then
  echo "ERROR: StreamableDTO.h not found under $STREAMABLEDTO_SRC - set STREAMABLEDTO_SRC to its src/ directory" >&2
  exit 1
fi

TESTTOOL_SRC="${TESTTOOL_SRC:-$HOME/Arduino/libraries/TestTool/src}"
if [ ! -f "$TESTTOOL_SRC/TestTool.h" ]; then
  echo "ERROR: TestTool.h not found under $TESTTOOL_SRC - set TESTTOOL_SRC to its src/ directory" >&2
  exit 1
fi

# -fpermissive: several SDStorage headers/.cpp files repeat a default
# argument in both the declaration and the definition, and a few
# pre-existing const-correctness violations, none of which anything but
# Arduino's own toolchain (-fpermissive baked in) tolerates.
# -DDEBUG: enables this suite's own SDStorageHal::print/println
# diagnostics, all gated #if defined(DEBUG) - without it none of that
# code (including inside fsck()) is even compiled here.
# BAREMETALHAL_FF_TEST_HOOKS builds FatFs's f_link(), which the recovery tests use to make
# entries that share a chain.
COMMON_FLAGS=(-Wall -Wextra -Os -fpermissive -DNO_ARDUINO -DHAL_AVR -DDEBUG -DBAREMETALHAL_FF_TEST_HOOKS -DF_CPU=16000000UL \
  -DSD_CS_PORT="${CS_PIN:0:1}" -DSD_CS_BIT="${CS_PIN:1:1}" -mmcu=atmega2560 -ffunction-sections -fdata-sections \
  -I "$DIR/../../src" -I "$STREAMABLEDTO_SRC" -I "$BAREMETALHAL_SRC" -I "$TESTTOOL_SRC")
CXXFLAGS=(-std=gnu++11 "${COMMON_FLAGS[@]}")
CFLAGS=(-std=gnu99 "${COMMON_FLAGS[@]}")

mkdir -p "$OBJ_DIR"

# build_archive <name> <src-root>
#
# Compiles every *.cpp (avr-g++) and *.c (avr-gcc) found recursively
# under <src-root> and archives the resulting objects into
# $BUILD_DIR/lib<name>.a. Prints the archive path.
build_archive() {
  local name="$1"
  local src_root="$2"
  local objdir="$OBJ_DIR/$name"
  mkdir -p "$objdir"

  local objs=()
  local src rel obj

  while IFS= read -r -d '' src; do
    rel="${src#"$src_root"/}"
    obj="$objdir/${rel//\//_}.o"
    "$AVRGXX" "${CXXFLAGS[@]}" -c "$src" -o "$obj"
    objs+=("$obj")
  done < <(find "$src_root" -name '*.cpp' -print0 | sort -z)

  while IFS= read -r -d '' src; do
    rel="${src#"$src_root"/}"
    obj="$objdir/${rel//\//_}.o"
    "$AVRGCC" "${CFLAGS[@]}" -c "$src" -o "$obj"
    objs+=("$obj")
  done < <(find "$src_root" -name '*.c' -print0 | sort -z)

  local archive="$BUILD_DIR/lib${name}.a"
  rm -f "$archive"
  "$AVRAR" rcs "$archive" "${objs[@]}"
  echo "$archive"
}

build_archive sdstorage "$DIR/../../src" >/dev/null
build_archive streamabledto "$STREAMABLEDTO_SRC" >/dev/null
build_archive testtool "$TESTTOOL_SRC" >/dev/null
# Scoped to avr/ specifically (not all of BareMetalHAL's src/) - a future
# platform folder (e.g. src/esp32/) wouldn't compile under avr-g++.
build_archive baremetalhal "$BAREMETALHAL_SRC/avr" >/dev/null

"$AVRGXX" "${CXXFLAGS[@]}" \
  "$DIR/test-suite-avr.cpp" \
  -o "$BUILD_DIR/test-suite-avr.elf" \
  -Wl,--gc-sections \
  -L "$BUILD_DIR" -lsdstorage -lstreamabledto -ltesttool -lbaremetalhal

"$AVROBJCOPY" -O ihex -R .eeprom "$BUILD_DIR/test-suite-avr.elf" "$BUILD_DIR/test-suite-avr.hex"

echo "Built $BUILD_DIR/test-suite-avr.hex"

if $SIM_MODE; then
  HEX="$BUILD_DIR/test-suite-avr.hex"
  SIM_HEX="${HEX%.hex}.sim.hex"
  python3 - "$HEX" "$SIM_HEX" << 'EOF'
import sys

def checksum(data_bytes):
    return (0x100 - sum(data_bytes) % 0x100) % 0x100

with open(sys.argv[1]) as f_in, open(sys.argv[2], 'w') as f_out:
    for line in f_in:
        line = line.strip()
        if line[7:9] == '02':  # Extended Segment Address record
            segment = int(line[9:13], 16)
            upper16 = segment >> 12
            b = [0x02, 0x00, 0x00, 0x04, upper16 >> 8, upper16 & 0xFF]
            f_out.write(f':{b[0]:02X}{b[1]:02X}{b[2]:02X}{b[3]:02X}{b[4]:02X}{b[5]:02X}{checksum(b):02X}\n')
        else:
            f_out.write(line + '\n')
EOF
  echo "SimulIDE-compatible hex: $SIM_HEX"
fi
