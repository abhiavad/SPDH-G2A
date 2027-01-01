# WP3 firmware for the Arduino Uno R3, built again layer by layer

Work package 3 of the fault-tolerant telecommand decoder (group 2A), by Abhi.

**This is a rebuild.** A complete version already works: version 1.5 on the branch `wp3-arduino`, with the tag `wp3-reference-v1.5`. It passed its USB tests on a real Uno R3 on 1 January 2027. On this branch the same firmware is built again, one layer at a time, so that every layer is understood, explained and tested before the next one is added. The code of a layer comes from the reference, and is improved where something better is found.

**Written with AI (Claude) for Abhi**, both the reference and this rebuild, with unchanged code from Jos and Lucho, and tested against Simon's code. `ORIGIN.md` has the details.

## Steps

Every step is one commit. It adds the code of one layer, its diagram and its test.

| Step | Layer | What it adds | State |
| --- | --- | --- | --- |
| 1 | `01_team_code` | Jos's Hamming and CRC-16, Lucho's storage, and their tests | Done |
| 2 | `02_values` | The fixed values of the ICD, and the settings of WP3 | Not started |
| 3 | `03_frames` | Building and reading CAN frames | Not started |
| 4 | `04_interfaces` | What the program needs from the hardware, and the error counters | Not started |
| 5 | `05_command_check` | Is this command allowed? | Not started |
| 6 | `06_receiver` | Rebuilds a command from frames, and asks again for damaged ones | Not started |
| 7 | `07_sender` | Sends a result in frames, with retries | Not started |
| 8 | `08_send_queue` | Frames that wait for the CAN chip | Not started |
| 9 | `09_health` | Health, heartbeat, status and housekeeping | Not started |
| 10 | `10_execute` | Carries out a command and makes its result | Not started |
| 11 | `11_fault_hook` | Damages frames on purpose, for the tests | Not started |
| 12 | `12_storage` | The connection to Lucho's storage code | Not started |
| 13 | `13_uno_node` | The order of work, which connects all layers | Not started |
| 14 | `14_board` | CAN chip, output pin, EEPROM, watchdog, Serial Monitor and the sketch | Not started |
| 15 | - | All tests of the reference, on the computer and on the Uno | Not started |

There is no sketch before step 14, so until then nothing runs on the Uno. To use the firmware now, take the reference.

## Folders

| Folder | What is in it |
| --- | --- |
| `src/wp2_jos/`, `src/wp4_lucho/` | Teammates' code, unchanged |
| `src/wp3_abhi/<step>_<name>/` | The code of one layer. It may use only lower numbers |
| `tests/wp3_abhi/<step>_<name>/` | The test of that layer |
| `tests/wp4_lucho/` | Lucho's own tests, unchanged |

## How to test

In the folder `wp3-arduino`, in PowerShell or any other terminal:

```
python tests/run_tests.py
```

It tests the layers that exist, in order, and stops at the first one that fails. `python tests/run_tests.py 6` stops after step 6. The last line must start with `PASSED`.

- **Needs:** Python, and the compiler `g++`. The Arduino IDE has only a compiler for the Uno, which cannot make programs for the computer.
- **`g++` on Windows**, once: run `winget install --exact --id BrechtSanders.WinLibs.POSIX.UCRT` in PowerShell. Then open a new PowerShell window. The download is 276 MB.
- **Each layer is built from a copy with only the layers below it.** A layer that needs a higher one does not build.

| Step | Expected |
| --- | --- |
| 1 | Simon's codec against the ICD: 5 checks, 0 failed. Jos's codec against Simon's: 67792 checks, 0 different. Lucho's own tests: 85837 checks, 0 wrong |
