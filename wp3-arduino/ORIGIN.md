# Who made what in WP3

**In short:** the WP3 code and its documents were written with AI (Claude), for Abhi. Files from Jos, Lucho, Simon and Adafruit are used unchanged. Abhi made the decisions and ran the tests on the real Uno.

| Folder | Work package and owner | Who changes it | Origin |
| --- | --- | --- | --- |
| `src/wp3_abhi/`, `design/`, `tests/wp3_abhi/`, `tests/run_tests.sh`, `tools/`, `wp3-arduino.ino`, the documents | WP3, Abhi | Abhi | Written with AI (Claude). Each code file says so in the line that starts with "Origin" |
| `src/wp2_jos/` | WP2, Jos | Jos, in `stm32-mbed/src` | Unchanged copy: Hamming and CRC-16 |
| `src/wp4_lucho/`, `tests/wp4_lucho/` | WP4, Lucho | Lucho, in `WP4-draft` on his branch | Unchanged copy: safe storage, duplicates, recovery, and his tests |
| `../gs/` | WP1, Simon | Simon | Not copied. The computer tests read it to know the right answers |
| `libraries/` | Adafruit | Nobody | Unchanged copy of MCP2515 0.2.1, CAN 0.2.3 and BusIO 1.17.4, with their licences |
| Not in this repository | Arduino | Nobody | AVR core 1.8.6, with the SPI and EEPROM libraries |

- **Why copies:** the Arduino IDE builds only files inside the sketch folder and installed libraries. The computer tests need the library source in a fixed version; the IDE uses the installed libraries.
- `SOURCE.txt` in each copied folder names its commit. `tools/take_updates.py` replaces the copies; nobody edits them here.
- How a teammate made their own files is not recorded here.

## What WP3 writes itself, and why

| Part | Why nothing existing is used |
| --- | --- |
| CAN messages: receive, send, retry, telemetry | Nobody else has CAN code for the ICD yet. Jos's `main.cpp` sends a test frame to itself |
| Command check and execution | Lucho's code leaves both to the communication code. Simon's is Python and cannot run on the Uno, so it is used to check ours |
| `uno_eeprom.h` | Lucho's code asks each board for these three functions. They use the Arduino EEPROM library |
| `can_adafruit` | Only connects to the Adafruit library. The error counters are read directly, because the library's function for that is private |
| `icd.h` | Takes what Lucho's `config.h` has, and adds the values that only CAN and telemetry need. Simon's `icd.py` is Python |
| `put16()` | No teammate has a function for 2 bytes that can be called from outside |
| `stm32_partner` | Plays the STM32 in the USB tests until Jos's board can. Not part of the real program |
