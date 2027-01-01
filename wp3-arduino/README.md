# WP3 firmware for the Arduino Uno R3

Version 0.9, 1 January 2027. Work package 3 of the fault-tolerant telecommand decoder (group 2A), by Abhi.

The Uno receives telecommands from the STM32 over CAN, repairs or refuses damaged data, saves each command before it confirms it, carries it out, and returns the result. It recovers by itself after a restart.

**Written with AI (Claude) for Abhi**, with unchanged code from Jos, Lucho, Simon and Adafruit. `ORIGIN.md` says what came from whom.

| Read this | For |
| --- | --- |
| "How the code is organised" below | Which file does what, and in which order to read |
| `SOURCES.md` | What `[ICD 3.1 "..."]`, `[P-01]` and the other marks in the code mean |
| `ORIGIN.md` | What was written with AI, and what comes from teammates and libraries |

## Status

- **Tested:** on a computer, on a simulated Uno processor, and on a real Uno R3 over USB. Tests 1 and 2 on the real Uno were done with v0.7, test 3 with v0.7 and v0.9.
- **Not tested yet:** everything on a real CAN bus. The CAN module is not there yet, and its crystal value (P-02) is not filled in.
- **Not final:** Lucho's WP4 code is a draft, and the open points below need a decision.

| WP3 task | Status | Files in `src/` |
| --- | --- | --- |
| 1. MCP2515 setup | Written. Tested with the real library source and a simulated chip | `can_adafruit` |
| 2. CAN reception, ACK/NACK, reassembly | Written and tested | `tc_receiver` |
| 3. Hamming, CRC, command validation | Written and tested. Hamming and CRC-16 are Jos's code | `wp2/`, `can_frame`, `command_check` |
| 4. WP4 storage | Written and tested with Lucho's draft | `uno_eeprom.h`, `wp4_store`, `wp4/` |
| 5. The five commands and TEST_DATA | Written and tested | `command_executor`, `output_pin.h` |
| 6. Save and return the result | Written and tested | `tm_sender`, `uno_node`, `wp4_store` |
| 7. Heartbeat, diagnostics, bounded loop, reset recovery | Written and tested, with a watchdog time that was measured on the real Uno (P-28) | `telemetry`, `uno_node`, `watchdog.h` |
| 8. Receive-side fault injection | Written and tested. Six faults, switched on with a digit (P-10) | `fault_hook` |

## Board

The ICD and other team documents call this board "Nano". The firmware is made for an **Arduino Uno R3** (D-01).

- Uno R3 and Nano have the same processor (ATmega328P), RAM, EEPROM and pin numbers in the Arduino core.
- Names from the ICD and in Lucho's files still contain "Nano" (`NODE_NANO`, `ID_HEARTBEAT_NANO`). They mean this board.
- An Uno **R4** has a different processor. This firmware is not made for it.

## How the code is organised

Read the files in this order. Each one uses only files above it, except `uno_node` and the main sketch, which connect everything.

| File in `src/` | Job |
| --- | --- |
| `icd.h` | All fixed values of the ICD. The contract with the other boards |
| `wp3_config.h` | All values and rules that are still open, with their P-number |
| `wp2/codec` | Jos's Hamming (13,8) and CRC-16 |
| `can_frame` | Builds and decodes frames, cuts messages into segments, CRC of a message |
| `interfaces.h` | What the program needs from CAN, the output pin and storage |
| `diagnostics.h` | Counters and last error |
| `command_check` | Is this command allowed? |
| `tc_receiver` | Rebuilds a message from CAN frames |
| `tm_sender` | Sends a result or housekeeping in frames, with retries |
| `send_queue` | Frames that wait for the CAN chip |
| `telemetry` | Health, heartbeat, status, housekeeping |
| `command_executor` | Carries out a command and makes the result |
| `fault_hook` | Damages frames on purpose, for the fault tests |
| `uno_node` | The order of work in one loop |
| `can_adafruit`, `output_pin.h`, `uno_eeprom.h`, `watchdog.h` | The hardware |
| `wp4_store`, `wp4/` | The connection to Lucho's code, and his code |
| `usb_partner` | Plays the STM32 in the USB test build (P-29) |
| `../wp3-arduino.ino` | Creates the modules and connects them |

## Fault tolerance

| Fault | What the Uno does | Where |
| --- | --- | --- |
| One wrong bit in a codeword | Repairs it and counts it | `wp2/codec`, `readData()` |
| Two wrong bits | NACK `02`. Only that segment is sent again | `tc_receiver` |
| Damage that Hamming misses | The CRC over the complete message refuses it: NACK `01` | `tc_receiver` |
| Lost or repeated frame, lost answer | Retries with a limit. Repeated data is recognised and not added twice | `tc_receiver`, `tm_sender` |
| The same command again | Returns the saved result and does not execute it again | `wp4/fdir`, `uno_node` |
| Power cut during a save | The previous record stays valid. The new one goes into the other slot and is marked valid last | `wp4/storage` |
| Restart with an unfinished command | Continues it. Every current command gives the same end state when it is done twice | `wp4/fdir`, `wp4_store` |
| The program hangs | The watchdog restarts the board after 4 s | `watchdog.h` |
| Damaged storage | Refuses every command with NACK `0D` and reports health "error" | `wp4/fdir`, `telemetry` |
| The STM32 is silent for 3 s | Reports error `11` and health "degraded" | `telemetry` |

## Storage: how it works with Lucho's code

- Lucho's code decides whether a command is new, a duplicate, stale or refused, and what happens after a restart. `wp4_store` only translates.
- **Preparing the memory:** `storage_check` writes the first empty record when a person types `p`. The program never does it itself.
- **IDs must keep going up.** The saved ID survives a power cut, so a ground station that starts again at `00` gets NACK `16`. Prepare the memory again to start over.
- **Saving "started" fails:** the command is not executed. It is tried again when the STM32 repeats the message, or after a reset.
- **Saving the result fails three times:** the Uno stays busy until a reset, then executes the command again (WP4's rule).
- **Finding the saved ID:** WP4 has no function for it, so `wp4_store` asks for the result of each ID until one is known. This works without a change by Lucho.
- **During a save the Uno does nothing else.** CAN frames that arrive then can be lost, and the retries must recover them.

## Code from the team

Teammates' files are used unchanged and never edited here.

| From | Files | Copy here | Where WP3 uses it |
| --- | --- | --- | --- |
| Jos, `main`, `stm32-mbed/src` | `codec.h`, `codec.cpp` | `src/wp2/` | `can_frame.cpp`, `command_executor.cpp`, the USB test, and the computer tests |
| Lucho, `wp4-fdir-draft`, `WP4-draft` | All `.h` and `.cpp` files | `src/wp4/`, his tests in `tests/wp4/` | `wp4_store`, `uno_eeprom.h`, `telemetry.cpp` and `command_executor.cpp` |
| Simon, `main`, `gs` | 7 `.py` files | `tests/wp1/` | `tests/check_with_simon.py`: fixed values, Hamming, CRC-16, and the right answer to every command |

**Why copies:** the Arduino IDE builds only files inside the sketch folder. `SOURCE.txt` next to each copy names the commit.

**Updates:** after `git fetch --all`, run `python tools/take_updates.py` in this folder. For each teammate it takes the newest version, tests it, and puts the old copy back if the new one does not fit. With `g++` it runs all computer tests. Without `g++` it builds the sketches with the compiler of the Arduino IDE, and the USB tests must follow. It never commits or pushes.

### What the design absorbs, and what not

| Change by a teammate | What happens |
| --- | --- |
| Cleaner code, other comments, another folder or branch name | Taken automatically |
| Jos: other results for a byte or codeword | Refused by the computer tests, which compare him with Simon on every codeword. Without `g++`, `uno_check` shows it on the Uno |
| Simon: another fixed value, or another answer to a command | Refused. The two then read the ICD differently, and the team has to settle it |
| Lucho: another error code, size, slot or number of save tries | The build stops and says which one |
| Lucho: new layout version | The build stops. After you confirm it, old saved data is refused with NACK `0D` until the memory is prepared again with `storage_check`. A saved command that was not finished is then lost |
| Lucho: other saved bytes with the same layout version | Only the computer tests with `g++` notice it |
| Renamed or removed function | The build stops at that function. The file that calls it must be adapted by hand |
| `codec.h`, `fdir.h` or `error_protection.py` renamed | The script stops. Change `TEAMMATES` in the script |
| Same functions, but another meaning | Noticed only if one of the tests covers it |

### What WP3 writes itself, and why

| Part | Why nothing existing is used |
| --- | --- |
| CAN messages: receive, send, retry, telemetry | Nobody else has CAN code for the ICD yet. Jos's `main.cpp` sends a test frame to itself |
| Command check and execution | Lucho's code leaves both to the communication code. Simon's is Python and cannot run on the Uno, so it is used to check ours |
| EEPROM functions `uno_eeprom.h` | Lucho's draft has only the interface. They use the Arduino EEPROM library |
| CAN chip | The Adafruit library does the work. Only the error counters are read directly, because its function for that is private |
| `put16()` | No teammate has a function for 2 bytes that can be called from outside |
| `icd.h` | Lucho's `config.h` has only some of the values, and Simon's `icd.py` is Python. The build and the tests stop if they differ |
| `usb_partner` | It plays the STM32 in the USB test. Not part of the real program. Jos's real board replaces it |

## Open points and provisional values

Each one is marked with its number in the code. "Placeholder" means that no project document gives a value.

| No. | What | Now | Who decides | What to change |
| --- | --- | --- | --- | --- |
| P-01 | CAN speed. ICD says 125 kbit/s, STM32 `main.cpp` uses 500 | 125000 | Jos and Abhi | `CAN_BITRATE_BPS` in `wp3_config.h` |
| P-02 | Crystal of the CAN module | Placeholder: 0, CAN refuses to start | Abhi, from the marking on the module | `WP3_CRYSTAL_HZ` |
| P-03 | CS and INT pins. INT is not used yet | D10 and D2, not wired yet | Abhi, when wiring | `WP3_CAN_CS_PIN`, `PIN_CAN_INT` |
| P-04 | Pin of output 0 | D4, from the ICD | Abhi, after checking the wiring | `PIN_OUTPUT_0` |
| P-05 | Output 0 after an Uno reset | Placeholder: OFF | Lucho, Jos and Abhi | `OUTPUT_AFTER_RESET`. Restoring the last state also needs WP4 data |
| P-06 | When health is degraded or error | Placeholder: error if storage is damaged; degraded if CAN reports an error or the STM32 is silent for 3 s | The team | `healthRule()` |
| P-07 | What counts as a faulty message | Every frame or message refused for its content | The team, same on both boards | `countsAsFaulty()` |
| P-08 | NACK `09` when a partial message times out | Sent, with SEQ `FE` | Jos and Abhi | `NACK_ON_MESSAGE_TIMEOUT` |
| P-09 | Work per loop | 4 received frames, queue of 8, of which 3 places stay free while receiving | Abhi, after measuring | `MAX_RX_PER_LOOP`, `TX_QUEUE_SIZE`, `MIN_FREE_PLACES` |
| P-10 | Fault injection | Left out of the real program, always in the USB test build. A digit from 1 to 6 switches on one fault, once | Abhi and Jos | `WP3_FAULT_INJECTION`; the digits are in `armByDigit()` in `fault_hook.cpp` |
| P-11 | CAN_TEC and CAN_REC telemetry | Read from registers 1Ch and 1Dh of the chip, as the data sheet describes. **Not tested on hardware** | Abhi, after a test with the module | `READ_CAN_ERROR_COUNTERS`: `false` sends 0 |
| P-12 | A different TC_START while a message is still coming in | NACK `07` (busy) | Jos and Abhi | `onStart()` in `tc_receiver.cpp` |
| P-13 | Unknown command code | NACK `06` before saving. The ICD also has result code `01` for this | Jos and Abhi | `checkCommand()` in `command_check.cpp` |
| P-14 | Replies when the bus is blocked | Dropped after 250 ms, so that a saved command still runs | Abhi | `flush()` in `send_queue.cpp` |
| P-15 | RESULT_REQ while the storage is damaged | NACK `0D`. The ICD names only `07` and `16` for this request | Jos and Abhi | `answerResultRequest()` in `uno_node.cpp` |
| P-16 | Reset count | WP4 counts every start, also the first one. So status flag bit 4 (previous reset) is always set once the memory is prepared | Lucho and Abhi | `flags()` in `telemetry.cpp` |
| P-17 | Data without an accepted START, for example after a restart | NACK `03` with SEQ `FF`, so that the STM32 starts again | Jos and Abhi | `onData()` in `tc_receiver.cpp` |
| P-18 | Wrong segment number, or a repeated segment with other content | NACK `03`. After the last segment the expected SEQ is `FE` | Jos and Abhi | `onData()` in `tc_receiver.cpp` |
| P-19 | The STM32 answers our telemetry with busy (`07`) or full (`12`) | Repeat the whole message after 2 s. Codes that the ICD does not list as retryable stop the transfer | Jos and Abhi | `onNack()` in `tm_sender.cpp` |
| P-20 | Frame with a wrong number of bytes in STATUS_REQ, RESULT_REQ, heartbeat, TM_ACK or TM_NACK | Ignored | Jos and Abhi | `handle()` in `uno_node.cpp` |
| P-21 | Order of replying and saving | Replies go out first. Nothing is received during a save | Abhi, after measuring the save time | `poll()` and `receiveFrames()` in `uno_node.cpp` |
| P-22 | What the counters count | "Accepted segments": new data segments only. "Resends": every frame sent again | The team, same on both boards | `tc_receiver.cpp`, `tm_sender.cpp` |
| P-23 | USB text speed, and what happens without a CAN chip | 115200 baud. The program stops with a message and sends no heartbeat | Abhi | `USB_TEXT_BAUD`; `setup()` in the main sketch |
| P-24 | Saving "started" failed | Tried again when the STM32 repeats the command | Lucho and Abhi | `offerCommand()` in `uno_node.cpp` |
| P-25 | Status flag "ready" | Always set | Jos and Abhi | `flags()` in `telemetry.cpp` |
| P-26 | Status flag "CAN error" | Set when the last frame could not be sent | Abhi | `flags()` in `telemetry.cpp` |
| P-27 | RESULT_REQ while that result is already being sent | The transfer goes on and does not start again | Jos and Abhi | `returnResult()` in `uno_node.cpp` |
| P-28 | Watchdog time | **Confirmed:** 4 s. Measured on the real Uno: slowest save 473 ms, so 1.42 s for three; longest loop 395 ms | Abhi. Measure again when Lucho's save function changes | `WATCHDOG_TIME` |
| P-29 | USB test build | Off (`0`). It must be `0` in the final version | Abhi | `WP3_USB_TEST` |

## Findings in the Adafruit libraries

Used: Adafruit MCP2515 0.2.1, Adafruit CAN 0.2.3 and Adafruit BusIO 1.17.4. `libraries/` holds unchanged copies of the files used, for the tests.

- They have settings for 125 and 500 kbit/s, for both 8 and 16 MHz crystals. They assume 16 MHz unless told otherwise.
- `parsePacket()` returns 0 for a frame without data. STATUS_REQ (`0x102`) is such a frame, so code copied from the receiver example would miss it. The adapter uses `packetId()` instead.
- `endPacket()` waits until the frame is sent or the chip reports an error, with no time limit. The MCP2515 data sheet says a failed frame stays pending and is sent again. It does not say clearly whether the chip reports an error when no other board answers. Test this early (V-08). If it hangs, the heartbeat stops too.
- They read two receive buffers. Frames that arrive during a long EEPROM save can be lost; the ICD retries must recover them.
- There is no public function for the CAN error counters. `can_adafruit.cpp` reads them from the chip itself (P-11).
- Adafruit CAN lists only `samd` boards in `library.properties`. The Uno is not one of them. The one part needed here (`CANController`) contains no board-specific code and compiles for the ATmega328.

## How to test

### On a computer

Needs `g++` and Python. Run `sh tests/run_tests.sh`. Expected: `0 problems` for the fixed values (41 checks), `0 different` for Jos's code (67,796), `0 failed` for the program (117), storage (70), library (41) and USB build (11), and `0 wrong` for Lucho's tests. On Windows, run it in Git Bash. Without `g++`: `python tools/take_updates.py --test`.

- **Program tests:** all CAN bytes of ICD references A, B and C on the Uno side; the four ICD fault injection tests; every single and double bit error in every codeword; sequence, length, version, flag and timeout errors; duplicates; retries; recovery after a reset; a blocked bus.
- **Storage tests:** the program with Lucho's real code: a restart in every state, a power cut after every written byte of a command, damaged or unprepared memory, failed writes, every ID from `00` to `FE`, the EEPROM address limits and the exact saved bytes.
- **Library tests:** the real library source and the sketches with a simulated MCP2515. The simulation was made from the library source, so it cannot prove that the real chip works.
- **USB build tests:** the same series as test 3 below, with an EEPROM that is as slow as in the data sheet. Longest loop: 459 ms.
- **Not covered:** real hardware and real CAN timing.

| Build for the Uno | Program memory (of 32,256) | RAM (of 2,048) |
| --- | --- | --- |
| Real program, with 8 MHz filled in as an example | 19,526 | 1,264 |
| USB test build | 19,370 | 1,012 |

Built with Arduino AVR core 1.8.6 and avr-g++ 7.3. Arduino CLI, the program that the IDE uses, also builds all sketches. In simavr 1.6, a simulated ATmega328, the USB test build passes 21 of 21 and recovers after both watchdog restarts. The real program uses at most 494 bytes of stack there, plus 34 bytes that the library reserves, which leaves about 256 bytes of RAM free. Measure again after every larger change.

### On the Uno

Choose the board **Arduino Uno** and its port, and set the Serial Monitor to 115200 baud.

| Test | How | Result on the real Uno R3, v0.7, 1 January 2027 |
| --- | --- | --- |
| 1. Hamming and CRC-16 | Upload `bringup/uno_check/uno_check.ino` | `Passed 7 of 7` |
| 2. Storage | Upload `bringup/storage_check/storage_check.ino`. `s` shows the state, `p` prepares the memory, `t` runs the test. **`p` erases EEPROM addresses 0 to 287** | `Passed`. Save times 473, 378 and 30 ms |
| 3. The whole program over USB | Set `WP3_USB_TEST` to `1` in `src/wp3_config.h` and upload `wp3-arduino.ino`. `a` runs all tests, `w` and `x` make the program hang, `v` shows every frame. Set it back to `0` afterwards | `Passed 21 of 21`, longest loop 395 ms. The watchdog restarted the board both times, and the saved command was finished |

Since v0.7, one function that writes 4-byte numbers was replaced by Lucho's. Test 3 passed again with v0.9, with the same results.

In test 3 a small stand-in on the same Uno plays the STM32. It covers these tests of the page "Integration and verification" in part:

| V-test | Covered here | Still needs real CAN or both boards |
| --- | --- | --- |
| V-01/02 | Short commands and 100 characters | The way from the ground station |
| V-03/04 | Lost segment, lost ACK | Loss on a real bus |
| V-05/06/07 | One wrong bit, two wrong bits, wrong CRC | The STM32 side |
| V-10 | Status request | Display at the ground station |
| V-13, V-17 | Restart after ACK_STORED and during PROCESSING | Restart while the real STM32 is waiting |
| V-15/16 | Lost ACK_STORED. RESULT_REQ returns the saved result | Lost DONE between STM32 and ground station |
| V-20/23 | Same ID with other content (`13`), old ID (`16`) | Busy (`07`) from the real STM32 |

No V-test is passed by this alone, because the test plan asks for the real links.

### With the CAN module

Not done yet. Wiring for a loose MCP2515 module with TJA1050:

| Module | Uno | Source |
| --- | --- | --- |
| VCC | 5V | DomoticX |
| GND | GND | DomoticX |
| CS | D10 | DomoticX. SS in the Arduino core |
| SO | D12 | DomoticX. MISO in the Arduino core |
| SI | D11 | DomoticX. MOSI in the Arduino core |
| SCK | D13 | DomoticX, ICD 3.4 and the Arduino core |
| INT | D2 | DomoticX. Not used by the program yet |
| H, L | Leave open for this test | |

1. Install the three Adafruit libraries named above.
2. Read the crystal on the module and fill it in as `CRYSTAL_HZ` in `bringup/can_check/can_check.ino`. Upload it: "Step 1 OK" means that the wiring between Uno and module works. This does not prove the crystal value; that needs a second board on the bus.
3. Fill in the same value as `WP3_CRYSTAL_HZ` in `src/wp3_config.h`, and upload `wp3-arduino.ino`. The STM32 should see a heartbeat (`0x301`) every second.
4. For fault tests with the STM32, set `WP3_FAULT_INJECTION` to `1` and type a digit just before a command. 1 = one wrong bit, 2 = two wrong bits, 3 = wrong CRC, 4 = lost segment, 5 = lost ACK, 6 = lost ACK_STORED.

## Versions

- **0.9:** documents rewritten for the reader of this repository. No change in the program.
- **0.8:** not published. Jos's codec is checked against Simon's, and Lucho's `putNumber()` and `crc16()` replace our own functions. The update script also takes Simon's code and works without `g++`. Watchdog time confirmed by measurement. `ORIGIN.md` added. No change in what the board sends.
- **0.7:** Jos's CRC-16 and Hamming code replaces our own. Update script.
- **0.6:** every value and rule names its source. `uno_node` split into smaller modules. Watchdog, USB test build, fault switches, CAN error counters read from the chip.
- **0.5:** target board changed from the Nano to the Uno R3.
- **0.4:** Lucho's WP4 draft connected, EEPROM functions, storage check. Nothing is received while a command is saved or executed.
- **0.3:** first check over USB, pins D10 and D2, measured build size.
- **0.2:** real library source in the tests, D4 output.
- **0.1:** program logic and computer tests.
