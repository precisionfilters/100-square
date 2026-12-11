#!/bin/bash
# Host tests for the series firmware: each board's main.c is compiled for the
# PC against small stand-ins for the Pico SDK (stubs/) and a simulated RS485
# bus (sim_bus.c), then run. Needs clang (LLVM) on the PATH.
#   bash run_tests.sh            all boards
#   bash run_tests.sh ui2 bat1   just those
cd "$(dirname "$0")"
mkdir -p build
FW=..
boards=("$@")
[ ${#boards[@]} -eq 0 ] && boards=(io16 tc4 ui2 bat1 ac2 dc3 fresh2 level16 gpib1 ipfind1)
fail=0
for b in "${boards[@]}"; do
  for t in test_${b}.c test_${b}_*.c; do
    [ -f "$t" ] || continue
    exe="build/${t%.c}.exe"
    extra=""
    [ -d "$b" ] && extra="-I $b"
    if ! clang -std=c11 -Wall -D_CRT_SECURE_NO_WARNINGS -Wno-unused-function -g $extra -I stubs -I "$FW" -I "../../../$b/firmware" "$t" -o "$exe" 2> "build/${t%.c}.log"; then
      echo "== $t: BUILD FAILED"; cat "build/${t%.c}.log"; fail=1; continue
    fi
    out=$("./$exe" 2>&1); rc=$?
    n_pass=$(grep -c "  pass  " <<<"$out"); n_fail=$(grep -c "  FAIL  " <<<"$out")
    echo "== $t: $n_pass passed, $n_fail failed (exit $rc)"
    [ "$n_fail" -gt 0 ] || [ $rc -ne 0 ] && { grep "  FAIL  " <<<"$out"; fail=1; }
  done
done
exit $fail
