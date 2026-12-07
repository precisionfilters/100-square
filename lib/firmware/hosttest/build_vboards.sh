#!/bin/bash
# Build the virtual boards: each board's real firmware compiled for the PC,
# serving its RS485 port as raw Modbus RTU over TCP on 127.0.0.1.
#   bash build_vboards.sh            all boards that have a vboard_<board>.c
#   build/vboard_io16.exe [port]     run one (io16 5021, tc4 5022, ui2 5023, bat1 5025,
#                                    ac2 5026, dc3 5027, level16 5028, fresh2 5029)
cd "$(dirname "$0")"
mkdir -p build
fail=0
for f in vboard_*.c; do
  [ "$f" = vboard_bus.c ] && continue
  b=${f#vboard_}; b=${b%.c}
  extra=""; [ -d "$b" ] && extra="-I $b"
  if clang -std=c11 -O1 -D_CRT_SECURE_NO_WARNINGS -Wno-unused-function -Wno-deprecated-declarations $extra -I stubs -I .. -I "../../../$b/firmware" "$f" -o "build/vboard_$b.exe" -lws2_32 -lwinmm 2> "build/vboard_$b.log"; then
    echo "built build/vboard_$b.exe"
  else
    echo "== vboard_$b: BUILD FAILED"; cat "build/vboard_$b.log"; fail=1
  fi
done
exit $fail
