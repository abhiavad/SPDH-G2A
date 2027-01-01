# Who made what in WP3

For firmware v0.9, 1 January 2027.

**In short:** the WP3 code and its documents were written with AI (Claude), for Abhi. Files from Jos, Lucho, Simon and Adafruit are used unchanged. Abhi made the decisions and ran the tests on the real Uno.

| Origin | Files | Version |
| --- | --- | --- |
| Written with AI (Claude) for Abhi | `wp3-arduino.ino`, all files directly in `src/`, `bringup/*/*.ino`, `tests/` except `wp1/` and `wp4/`, `tools/`, and the three documents | This repository |
| Jos, unchanged: Hamming and CRC-16 | `src/wp2/` | `stm32-mbed/src`, commit 6a44b6b |
| Lucho, unchanged: safe storage, duplicates, recovery | `src/wp4/`, his tests in `tests/wp4/` | `WP4-draft`, commit b31d749 |
| Simon, unchanged: expected answers, only used in the tests | `tests/wp1/` | `gs`, commit b1d8b9c |
| Adafruit, unchanged. Licences are in the same folders | `libraries/` | MCP2515 0.2.1, CAN 0.2.3, BusIO 1.17.4 |
| Arduino core, with the SPI and EEPROM libraries | Not in this folder. Installed with the Arduino IDE | AVR core 1.8.6 |

- Each code file that was written with AI says so in a line that starts with "Origin".
- `SOURCE.txt` next to each copy names its commit. After an update, that file is right and this table may be older.
- `bringup/uno_check/` and `bringup/storage_check/` hold second copies of the same files, because the Arduino IDE needs them there.
- How a teammate made their own files is not recorded here.
