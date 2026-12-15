#!/usr/bin/env bash
# Runs both test suites. No camera, ESP32 or other hardware is needed.
#   Python test : needs python3 and numpy
#   ESP32 test  : needs g++ (the sketch is compiled on the PC against a fake Arduino layer)
set -u
cd "$(dirname "$0")/.."
mkdir -p tests/build
fail=0

echo "== driver_monitor.py logic (fake camera, MediaPipe and serial port)"
python3 tests/test_driver_monitor_logic.py | tail -n 1 || fail=1

echo "== safelink_esp32.ino logic (compiled on the PC)"
if g++ -std=c++17 -I tests/esp32_host/stubs -o tests/build/esp32_test tests/esp32_host/test_esp32_logic.cpp; then
    ./tests/build/esp32_test || fail=1
else
    echo "compile error"; fail=1
fi

if [ $fail -eq 0 ]; then echo "ALL TESTS PASSED"; else echo "SOME TESTS FAILED"; fi
exit $fail
