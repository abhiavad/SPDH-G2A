#!/bin/sh
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
# Builds and runs the computer tests. Needs g++ and Python. On Windows: run it in Git Bash.
#   sh tests/run_tests.sh              everything
#   sh tests/run_tests.sh tc_receiver  the modules up to and including tc_receiver, then stop
cd "$(dirname "$0")/.." || exit 1
LAST=$1
mkdir -p build
T=tests/wp3_abhi
JOS=$(ls src/wp2_jos/*.cpp)
LUCHO=$(ls src/wp4_lucho/*.cpp)
PROGRAM="$(ls src/wp3_abhi/program/*.cpp) $JOS $LUCHO"
SKETCH="$(ls src/wp3_abhi/*/*.cpp) $JOS $LUCHO"
UNO=$T/simulated_uno

FLAGS="-std=c++11 -fsanitize=address,undefined"
# g++ on Windows often lacks these memory checks. Then the tests run without them.
echo 'int main() { return 0; }' > build/try.cpp
if ! { g++ $FLAGS -o build/try build/try.cpp && ./build/try; } > /dev/null 2>&1; then
    FLAGS="-std=c++11 -static"
    echo "Note: this g++ has no memory checks. The tests run without them."
fi

# compile_and_run name, then the g++ options and files
compile_and_run() {
    name=$1; shift
    g++ $FLAGS -Wall -Wextra -Ibuild -I$UNO -o "build/$name" "$@" && "./build/$name" || exit 1
}

# Simon's code says what the answers must be.
PYTHON=
for p in python3 python py; do
    if "$p" -c "" > /dev/null 2>&1; then PYTHON=$p; break; fi
done
[ -n "$PYTHON" ] || { echo "error: Python not found"; exit 1; }
[ -n "$LAST" ] || "$PYTHON" -I tools/check_diagrams.py || exit 1
"$PYTHON" -I $T/check_with_simon.py --reference build/simon_reference.h || exit 1

# The teammates' code first, unchanged: everything else uses it.
compile_and_run test_codec $T/test_codec.cpp $JOS
g++ -std=c++11 -Wall -Isrc/wp4_lucho -o build/test_wp4 tests/wp4_lucho/test.cpp $LUCHO \
    && ./build/test_wp4 > build/test_wp4.txt; ok=$?
echo "Lucho's WP4 tests: $(tail -1 build/test_wp4.txt)"; [ $ok = 0 ] || exit 1

# The modules one by one, in the order of the layers. Each test is built from a copy that holds only the
# files named so far, so a module that needs a higher one does not build.
LAYERS=build/layers
rm -rf $LAYERS
add() {
    for file in "$@"; do mkdir -p "$LAYERS/$(dirname "$file")" && cp "$file" "$LAYERS/$file" || exit 1; done
}
module() {
    name=$1; shift
    add "$@" $T/modules/test_$name.cpp
    compile_and_run test_$name -Wshadow -I$LAYERS/src/wp4_lucho \
        $LAYERS/$T/modules/test_$name.cpp $(find $LAYERS -name '*.cpp' -not -path '*/modules/*')
    [ "$name" != "test_$LAST" ] || exit 0
}
P=src/wp3_abhi/program
add src/wp2_jos/* src/wp4_lucho/* tests/wp4_lucho/fake_memory.h $P/icd.h $P/wp3_config.h $T/check.h
module can_frame        $P/can_frame.* $T/frames.h
module diagnostics      $P/interfaces.h $P/diagnostics.h $T/stand_ins.h
module command_check    $P/command_check.*
module tc_receiver      $P/tc_receiver.*
module tm_sender        $P/tm_sender.*
module send_queue       $P/send_queue.*
module telemetry        $P/telemetry.*
module command_executor $P/command_executor.*
module fault_hook       $P/fault_hook.*
module wp4_store        $P/wp4_store.*
module serial_monitor   src/wp3_abhi/board/serial_*.* $T/simulated_uno/simulated_uno.*
if [ -n "$LAST" ]; then echo "There is no module $LAST in this list."; exit 1; fi

# WP3 as a whole: the logic alone, with Lucho's code, and then the sketch in its three builds.
compile_and_run test_logic -Wshadow -DWP3_FAULT_INJECTION=1 $T/test_logic.cpp $PROGRAM
compile_and_run test_storage -Wshadow -Isrc/wp4_lucho $T/test_storage.cpp $UNO/simulated_uno.cpp $PROGRAM
compile_and_run test_usb_tests -DWP3_BUILD=1 $T/test_usb_tests.cpp $UNO/simulated_uno.cpp $SKETCH
# 8 MHz is a value for this simulation only, not for the real board.
for build in 0 2; do
    compile_and_run test_real_program_$build -DWP3_BUILD=$build -DWP3_CRYSTAL_HZ=8000000L \
        -Wno-overloaded-virtual -Wno-unused-parameter -Ilibraries/Adafruit_MCP2515 \
        -Ilibraries/Adafruit_CAN -Ilibraries/Adafruit_BusIO \
        $T/test_real_program.cpp $UNO/*.cpp $SKETCH libraries/*/*.cpp
done
