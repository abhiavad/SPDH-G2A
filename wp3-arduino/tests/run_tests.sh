#!/bin/sh
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
# Builds and runs the computer tests. Needs g++ and Python. On Windows: run it in Git Bash.
cd "$(dirname "$0")/.." || exit 1
mkdir -p build
# The Uno check must use the same code as the program.
for f in can_frame.h icd.h wp2/codec.h wp2/codec.cpp; do
    cmp "src/$f" "bringup/uno_check/$(basename $f)" || exit 1
done
sed 's#"wp2/#"#' src/can_frame.cpp | cmp - bringup/uno_check/can_frame.cpp || exit 1
# So must the storage check.
for f in src/wp4/*.h src/wp4/*.cpp; do
    cmp "$f" "bringup/storage_check/$(basename "$f")" || exit 1
done
sed 's#"wp4/#"#' src/uno_eeprom.h | cmp - bringup/storage_check/uno_eeprom.h || exit 1

FLAGS="-std=c++11 -fsanitize=address,undefined"
# g++ on Windows often lacks these memory checks. Then the tests run without them.
echo 'int main() { return 0; }' > build/try.cpp
if ! { g++ $FLAGS -o build/try build/try.cpp && ./build/try; } > /dev/null 2>&1; then
    FLAGS="-std=c++11 -static"
    echo "Note: this g++ has no memory checks. The tests run without them."
fi
LOGIC=$(ls src/*.cpp src/wp2/*.cpp src/wp4/*.cpp | grep -v 'can_adafruit\|usb_partner')

# Simon's code says what the answers must be.
PYTHON=
for p in python3 python py; do
    if "$p" -c "" > /dev/null 2>&1; then PYTHON=$p; break; fi
done
[ -n "$PYTHON" ] || { echo "error: Python not found"; exit 1; }
"$PYTHON" -I tests/check_with_simon.py --reference build/simon_reference.h || exit 1

# Jos's code first: everything else uses it.
g++ $FLAGS -Wall -Wextra -Ibuild -o build/test_codec tests/test_codec.cpp src/wp2/codec.cpp \
    && ./build/test_codec || exit 1

g++ $FLAGS -Wall -Wextra -Wshadow -DWP3_FAULT_INJECTION=1 \
    -Ibuild -Itests/simulated_board -o build/test_wp3 tests/test_wp3.cpp $LOGIC && ./build/test_wp3 || exit 1

# The program with Lucho's WP4 code, then his own tests, both unchanged.
g++ $FLAGS -Wall -Wextra -Wshadow -Isrc/wp4 -Itests/simulated_board \
    -o build/test_storage tests/test_storage.cpp $LOGIC && ./build/test_storage || exit 1
g++ -std=c++11 -Wall -Isrc/wp4 -o build/test_wp4 tests/wp4/test.cpp src/wp4/*.cpp \
    && ./build/test_wp4 > build/test_wp4.txt; ok=$?
echo "Lucho's WP4 tests: $(tail -1 build/test_wp4.txt)"; [ $ok = 0 ] || exit 1

# CS pin 10 and 8 MHz are values for this simulation only, not for the real board.
g++ $FLAGS -Wall -Wno-overloaded-virtual -DWP3_CAN_CS_PIN=10 -DWP3_CRYSTAL_HZ=8000000L \
    -DCS_PIN=10 -DCRYSTAL_HZ=8000000L \
    -Itests/simulated_board -Ilibraries/Adafruit_MCP2515 -Ilibraries/Adafruit_CAN \
    -Ilibraries/Adafruit_BusIO -o build/test_library tests/test_library.cpp \
    tests/simulated_board/*.cpp src/*.cpp src/wp2/*.cpp src/wp4/*.cpp libraries/*/*.cpp && ./build/test_library || exit 1

# The USB test build: the same source files with WP3_USB_TEST=1.
g++ $FLAGS -Wall -Wextra -DWP3_USB_TEST=1 -Itests/simulated_board -o build/test_usb \
    tests/test_usb.cpp tests/simulated_board/*.cpp src/*.cpp src/wp2/*.cpp src/wp4/*.cpp && ./build/test_usb || exit 1
