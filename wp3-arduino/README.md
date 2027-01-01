# WP3 firmware for the Arduino Uno R3

Work package 3 of the fault-tolerant telecommand decoder (group 2A), by Abhi.

The Uno receives telecommands from the STM32 over CAN, repairs or refuses damaged data, saves each command before it confirms it, carries it out, and returns the result. It recovers by itself after a restart.

**Written with AI (Claude) for Abhi**, with unchanged code from Jos, Lucho and Adafruit, and tested against Simon's code.

| Read this | For |
| --- | --- |
| This file | What the firmware does, how to read, change and test it, and what is still open |
| `ORIGIN.md` | Who made which folder, who may change it, and why WP3 writes some parts itself |
| `SOURCES.md` | What `[ICD 3.1 "..."]`, `[P-01]` and the other marks in the code mean |

## Status

- **This is the frozen reference.** The program does not change any more on this branch. WP3 is built again from it, layer by layer, on the branch `wp3-layers`.
- **Tested:** on a computer, and on a real Uno R3 over USB (version 1.5, commit `cb4efa7`, 1 January 2027).
- **Not tested yet:** everything on a real CAN bus. The CAN module is not there yet (P-02).
- **Not final:** Lucho's WP4 code is a draft, and the open points below need a decision.

The ICD and other team documents call this board "Nano". The firmware is made for an **Arduino Uno R3** (D-01), which has the same processor (ATmega328P), memory and pin numbers. Names such as `NODE_NANO` mean this board. An Uno R4 has another processor and does not fit.

## How the code is organised

| Folder | What is in it |
| --- | --- |
| `src/wp3_abhi/program/` | The program. No hardware, so a computer can test it |
| `src/wp3_abhi/board/` | The hardware: CAN chip, output pin, EEPROM, Serial Monitor, watchdog |
| `src/wp3_abhi/usb_tests/` | Tests that run on the Uno. Not part of the real program |
| `src/wp2_jos/`, `src/wp4_lucho/` | Teammates' code, unchanged |
| `design/explain/` | Four diagrams that explain the design. **Start here** |
| `design/code/` | Diagrams of the program, compared with the code. See "Working with the diagrams" |
| `tests/` | Tests that run on a computer, again with one folder per person |
| `libraries/` | The Adafruit code that the computer tests use |
| `tools/` | Two scripts: take teammates' updates, and compare the diagrams with the code |

Start with the four diagrams in `design/explain/`. Then read the program in this order, with `design/code/` next to it. Each file uses only files above it, except `uno_node` and the main sketch, which connect everything.

| File | Job | WP3 task |
| --- | --- | --- |
| `program/icd.h` | The fixed values of the ICD | - |
| `program/wp3_config.h` | The settings that can still change | - |
| `program/can_frame` | Builds and decodes frames, cuts messages into segments | 2, 3 |
| `program/interfaces.h` | What the program needs from CAN, the output pin, storage and the Serial Monitor | - |
| `program/diagnostics.h` | Counters and last error | 7 |
| `program/command_check` | Is this command allowed? | 3 |
| `program/tc_receiver` | Rebuilds a message from frames and answers each frame | 2, 3 |
| `program/tm_sender` | Sends a result or housekeeping in frames, with retries | 6 |
| `program/send_queue` | Frames that wait for the CAN chip | 2 |
| `program/telemetry` | Health, heartbeat, status, housekeeping | 7 |
| `program/command_executor` | Carries out a command and makes the result | 5 |
| `program/fault_hook` | Damages frames on purpose, for the fault tests | 8 |
| `program/wp4_store` | The connection to Lucho's storage code | 4, 6 |
| `program/uno_node` | The order of work in one loop | 6, 7 |
| `board/can_adafruit` | The CAN chip | 1 |
| `board/output_pin.h` | The output pin | 5 |
| `board/uno_eeprom.h` | The EEPROM functions that Lucho's code asks for | 4 |
| `board/serial_monitor` | Tells on the Serial Monitor what was wrong with a received frame | 7 |
| `board/serial_text` | How a byte and a frame look on the Serial Monitor | - |
| `board/watchdog` | Restarts the board when the program hangs | 7 |
| `wp3-arduino.ino` | Creates the modules and connects them | - |

WP3 tasks: 1 MCP2515 setup, 2 CAN reception and reassembly, 3 Hamming, CRC and validation, 4 storage, 5 commands, 6 saving and returning the result, 7 heartbeat, diagnostics and reset recovery, 8 fault injection. All are written and tested as far as "Status" says.

## Fault tolerance

| Fault | What the Uno does | Where |
| --- | --- | --- |
| One wrong bit in a codeword | Repairs it and counts it | Jos's `codec`, `readData()` in `tc_receiver` |
| Two wrong bits | NACK `02`. Only that segment is sent again | `tc_receiver` |
| Damage that Hamming misses | The CRC over the complete message refuses it: NACK `01` | `tc_receiver` |
| Lost or repeated frame, lost answer | Retries with a limit. Repeated data is recognised and not added twice | `tc_receiver`, `tm_sender` |
| The same command again | Returns the saved result and does not execute it again | Lucho's `fdir`, `uno_node` |
| Power cut during a save | The previous record stays valid. The new one goes into the other slot and is marked valid last | Lucho's `storage` |
| Restart with an unfinished command | Continues it. Every current command gives the same end state when it is done twice | Lucho's `fdir`, `wp4_store` |
| The program hangs | The watchdog restarts the board (P-28) | `watchdog` |
| Damaged storage | Refuses every command with NACK `0D` and reports health "error" | Lucho's `fdir`, `telemetry` |
| The STM32 is silent | Reports error `11` and health "degraded" | `telemetry` |

**Damage in a command from the STM32, by place.** It does not matter who or what caused it. `test_tc_receiver` tries every single wrong bit in all three frames of an ICD example: the message always arrives in the end, and a wrong one is never accepted.

| Damaged part | What the Uno does |
| --- | --- |
| Codeword, one wrong bit | Repairs it. The STM32 sees the count in the housekeeping, every 5 s, and in `TM_STATUS` |
| Codeword, two wrong bits or an unused bit | Asks for that segment again: NACK `02` |
| Segment number | Asks for the expected segment: NACK `03` |
| Message ID in a data frame | No answer, as the ICD says. The STM32 sends it again after 250 ms |
| Message ID or CRC in the START | Found later. The message is asked for again with `01`, or stops after 2 s with `09` |
| Version, flags or length in the START | Refuses it: NACK `05`, `0F` or `04` (P-34) |
| Short frames: requests, acknowledgements, heartbeat | The ICD relies on the CRC of the CAN chip. A wrong size is ignored (P-20) |

**On the Serial Monitor** (115200 baud) the Uno tells what was wrong, in the real program too. Good frames give no text. Byte 0 is the first data byte of the frame; bit 0 is the lowest. All bytes are hexadecimal.

```
Problem in frame: 101 02 00 14 85 13 04 06 18
  Byte 3, bit 0 wrong: 85 must be 84. Data byte: 41
  Repaired. Nothing has to be sent again
Totals: accepted segments 5, repaired 1
  refused 0, wrong CRC 0, not shown 0
```

- The program never waits for the text. It prints at most one line per loop, and only when the last one has gone out.
- It keeps three reports. When more problems come at once, the others are only counted, under "not shown".
- With a wrong CRC, nobody can know which bit was wrong: Hamming did not see it.

## Storage: how it works with Lucho's code

- Lucho's code decides whether a command is new, a duplicate, stale or refused, and what happens after a restart. `wp4_store` only translates.
- **Preparing the memory:** the USB tests write the first empty record when a person types `p`. The program never does it itself.
- **IDs must keep going up.** The saved ID survives a power cut, so a ground station that starts again at `00` gets NACK `16`. Prepare the memory again to start over.
- **Saving the result fails every time:** the Uno stays busy until a reset, then executes the command again (WP4's rule). For "started", see P-24.
- **Finding the saved ID:** WP4 has no function for it, so `wp4_store` asks for the result of each ID until one is known.

## Changing the code

| To change | Edit | Then |
| --- | --- | --- |
| A setting: crystal, pin, speed | `wp3_config.h` | Run the tests |
| An open rule | The place named in "Open points" | Run the tests |
| A value of the ICD | The ICD first, then `icd.h`. If Lucho's `config.h` has it, he changes it | Run the tests. They compare with Simon |
| Add a command | 1. `icd.h`: its code. 2. `checkCommand()`: may it be saved? 3. `execute()` in `command_executor.cpp`: what it does. 4. `test_command_check.cpp`, `test_command_executor.cpp` and the series in `usb_tests.cpp` | Run the tests. A command that is missing in step 2 is refused with NACK `06` |
| Teammates' code | Never here. Ask the owner, or take the update | See below |

### Working with the diagrams

There are two sets. Each picture names its ICD sections, requirements (SYS) and tests (V).

| Folder | For | Diagrams |
| --- | --- | --- |
| `design/explain/` | Understanding the design, in plain words. Each fits on one page or slide | A the system, B one command with its real frames, C a saved command and a restart, D three faults |
| `design/code/` | Checking the code. They are its pseudocode, with the names of the code | 01 to 22, see below |

| Subject | Diagrams in `design/code/` |
| --- | --- |
| Overview and start | `01_files`, `02_start_up` (with a legend), `03_one_loop` |
| Receive | `04_received_frame`, `05_start_frame`, `06_data_frame`, `07_command_check`, `08_receiver_states` |
| Save and carry out | `09_command_to_result`, `10_execute`, `20_read_commands`, `11_storage` |
| Send the result | `12_sender`, `13_sender_answers`, `14_sender_states`, `15_send_queue` |
| Health and test faults | `16_health`, `17_fault_hook` |
| Hardware | `18_can_chip`, `19_eeprom` |
| Serial Monitor | `21_problem_reports`, `22_problem_texts` |

**Code and diagram change together, in the same commit.**

- **From diagram to code:** change the diagram first, then the code, until `python tools/check_diagrams.py` reports `0 differences`.
- **From code to diagram:** change the code and run the same command. It names the first step that differs. `python tools/check_diagrams.py --show UnoNode::poll` prints how the code of that function is drawn now, ready to copy. `--show TcReceiver` does this for the states of a class and `--show modules` for the files.

| Diagram | Compared automatically | A person must compare |
| --- | --- | --- |
| `explain/` A to D | Names and CAN IDs of frames. Their bytes, against the test that uses the frames of the ICD. In C, the names of the states | **The order of events, the arrows and all other words** |
| `01_files` | Files, public functions, who includes whom | Owner and colour of each group |
| `08_receiver_states`, `14_sender_states` | The states, and which function changes to which state | Where an arrow starts, and the words after the function name |
| All others in `code/` | Every step, condition, loop and `return` of the drawn functions, word for word and in order | Notes |
| Every diagram | Numbers in a line such as `!$SEGMENT_ACK_MS = 250` | Numbers that are typed in the text |

- **Every function in `program/`, `board/` and the main sketch that has a condition, a comparison or a loop must be drawn.** The check fails and names it if it is not.
- **Not compared:** the content of the functions that are not drawn. They only fill in bytes, pass something on or set start values. `--show undrawn` lists them. The tests cover them.
- In the steps, `icd::`, `cfg::`, types, and variables without a value or with 0 are left out.
- The check shows that diagram and code say the same. It does not show that either is right; the tests do that.

**Making the pictures** needs Java and `plantuml.jar` from https://github.com/plantuml/plantuml/releases. Run `java -jar plantuml.jar design/explain design/code` in this folder; the pictures appear next to the diagrams and are not committed. PlantUML cuts off a PNG at 4,096 pixels; a longer diagram needs `-tsvg` or a split. This works without an internet connection. The website plantuml.com also draws them, but then the diagram is sent to an outside server.

### Taking updates from the team

After `git fetch --all`, run `python tools/take_updates.py` in this folder.

- **Jos and Lucho:** it takes the newest version, tests it, and puts the old copy back if the new one does not fit.
- **Simon:** his folder `gs/` is used directly. It checks whether his newest version fits. His code itself arrives when his branch is merged.
- With `g++` it runs all computer tests. Without `g++` it builds the sketch with the compiler of the Arduino IDE, and the USB tests must follow.
- It never commits or pushes.

| Change by a teammate | What happens |
| --- | --- |
| Cleaner code, other comments, another folder or branch name | Taken automatically |
| Jos: other results for a byte or codeword | Refused by the computer tests. Without `g++`, letter `c` of the USB tests shows it |
| Simon: another fixed value, or another answer to a command | Reported. The two then read the ICD differently, and the team has to settle it |
| Lucho: another size, slot or number of save tries | The build stops and says which one |
| Lucho: another error code or command code | `icd.h` follows him. The comparison with Simon refuses it if Simon has another value |
| Lucho: new layout version | The build stops. After you confirm it, old saved data is refused with NACK `0D` until the memory is prepared again. A saved command that was not finished is then lost |
| Lucho: other saved bytes with the same layout version | Only the computer tests with `g++` notice it |
| Renamed or removed function | The build stops at that function. The file that calls it must be adapted by hand |
| `codec.h`, `fdir.h` or `error_protection.py` renamed | The script stops. Change `TEAMMATES` in the script |
| Same functions, but another meaning | Noticed only if one of the tests covers it |

## Open points

No project document settles these, or two documents differ. The number stands in the code at the place named here, with the reason for the choice. Names in capitals are in `wp3_config.h`, with their values.

| No. | Open point | Chosen for now | Who decides | Place |
| --- | --- | --- | --- | --- |
| P-01 | CAN speed: the ICD and Jos's `main.cpp` differ | The ICD value | Jos and Abhi | `CAN_BITRATE_BPS` |
| P-02 | Crystal of the CAN module | **Not filled in.** CAN refuses to start | Abhi, from the marking on the module | `WP3_CRYSTAL_HZ` |
| P-03 | CS and INT pins of the CAN module | The pins of the shop's example. INT is not used | Abhi, when wiring | `WP3_CAN_CS_PIN`, `PIN_CAN_INT` |
| P-04 | Pin of output 0 | The ICD pin | Abhi, after checking the wiring | `PIN_OUTPUT_0` |
| P-05 | Output 0 after a reset | OFF. No document says it | Lucho, Jos and Abhi | `OUTPUT_AFTER_RESET` |
| P-06 | When health is degraded or error | Error: storage damaged. Degraded: CAN error or silent STM32. No document says it | The team | `Telemetry::health()` |
| P-07 | What counts as a faulty message | Every frame or message refused for its content | The team, same on both boards | `countsAsFaulty()` in `diagnostics.h` |
| P-08 | Who reports a message that stops halfway | The Uno, with NACK `09` | Jos and Abhi | `NACK_ON_MESSAGE_TIMEOUT` |
| P-09 | Work per loop and size of the queue | Own numbers | Abhi, after measuring with CAN | `MAX_RX_PER_LOOP` and the two values below it |
| P-10 | Fault injection | Left out of the real program, always in the USB tests | Abhi and Jos | `WP3_FAULT_INJECTION` |
| P-11 | CAN error counters in the telemetry | Read from the chip. Not tested on hardware | Abhi, after a test with the module | `READ_CAN_ERROR_COUNTERS` |
| P-12 | A different TC_START while a message is still coming in | NACK `07` (busy) | Jos and Abhi | `onStart()` in `tc_receiver.cpp` |
| P-13 | Unknown command code. The ICD has two codes for it | NACK `06` before saving | Jos and Abhi | `checkCommand()` |
| P-14 | Replies when the bus is blocked | Dropped, so that a saved command still runs | Abhi | `flush()` in `send_queue.cpp` |
| P-15 | RESULT_REQ while the storage is damaged | NACK `0D` | Jos and Abhi | `UnoNode::answerResultRequest()` |
| P-16 | Reset count. WP4 also counts the first start | The flag "previous reset" is always set | Lucho and Abhi | `flags()` in `telemetry.cpp` |
| P-17 | Data without an accepted START, for example after a restart | NACK `03` with SEQ `FF`, so that the STM32 starts again | Jos and Abhi | `onData()` in `tc_receiver.cpp` |
| P-18 | Wrong segment number, or a repeated segment with other content | NACK `03` | Jos and Abhi | `onData()` in `tc_receiver.cpp` |
| P-19 | The STM32 answers our telemetry with busy or full | The whole message is repeated later. Codes that the ICD does not call retryable stop it | Jos and Abhi | `onNack()` in `tm_sender.cpp` |
| P-20 | Short frames with a wrong number of bytes | Ignored | Jos and Abhi | `UnoNode::handle()`, `onAck()` and `onNack()` in `tm_sender.cpp` |
| P-21 | Order of replying and saving | Replies go out first. Nothing is received during a save | Abhi, after measuring with CAN | `UnoNode::poll()` |
| P-22 | What the counters count | New data segments; every frame sent again | The team, same on both boards | `repaired()`, `segmentAccepted()` and `sentAgain()` in `diagnostics.h` |
| P-23 | No CAN chip found | The program stops with a text over USB and sends no heartbeat | Abhi | `setup()` |
| P-24 | Saving "started" failed | The command is not executed. Tried again when the STM32 repeats it, or after a reset | Lucho and Abhi | `UnoNode::offerCommand()` |
| P-25 | Status flag "ready" | Always set | Jos and Abhi | `flags()` in `telemetry.cpp` |
| P-26 | Status flag "CAN error" | Set when the last frame could not be sent | Abhi | `flags()` in `telemetry.cpp` |
| P-27 | RESULT_REQ while that result is already being sent | The transfer goes on | Jos and Abhi | `UnoNode::returnResult()` |
| P-28 | Watchdog time | Confirmed by measuring on the real Uno | Abhi. Measure again when Lucho's save function changes | `WATCHDOG_TIME` in `watchdog.h` |
| P-29 | Which program is built | The real program. It must stay `0` in the version that is handed in | Abhi | `WP3_BUILD` |
| P-30 | Storage damaged or not prepared at start-up: what "last error" says | `0D`, from the start | Abhi and Jos | `UnoNode::begin()` |
| P-31 | What "4 attempts in total" means for a result of several frames | 4 per frame and 4 per message. In the worst case `TM_START` goes out 16 times | Jos and Abhi | `retrySegment()` and `retryMessage()` in `tm_sender.cpp` |
| P-32 | Restart when the last command was already finished. The ICD says "Return the saved result" | The result is sent when the STM32 asks for it, not by itself | Jos and Abhi | `UnoNode::begin()`, `Wp4Store::begin()` |
| P-33 | A refused RESULT_REQ: is it the "last error" in the reports? | Yes, like every other NACK | Jos and Abhi | `UnoNode::refuse()` |
| P-34 | A damaged version, flags or length in a START. The ICD gives the NACK codes `05`, `0F` and `04`, but does not say that the STM32 may try again after them | The Uno refuses it. The computer test lets the STM32 send the message again | Jos and Abhi | `onStart()` in `tc_receiver.cpp` |

**Two limits of the Adafruit library to test first with the module**

- `endPacket()` waits without a time limit until the frame is sent or the chip reports an error. The data sheet does not say clearly what happens when no other board answers. If it hangs, the heartbeat stops and the watchdog restarts the board (V-08).
- The chip has two receive buffers. Frames that arrive during a long save can be lost, and the retries must recover them.

## How to test

### On a computer

Needs `g++` and Python. Run `sh tests/run_tests.sh`, on Windows in Git Bash. Without `g++`, `python tools/take_updates.py --test` runs the part that needs only Python and the Arduino compiler. `sh tests/run_tests.sh tc_receiver` stops after the module that you name.

| Test | Expected | What it checks |
| --- | --- | --- |
| `check_diagrams.py` | 26 diagrams, 0 differences | The diagrams in `design/` against the code |
| `check_with_simon.py` | 42 checks, 0 problems | The ICD values, and the answer to each command, against Simon's code |
| `test_codec` | 67792 checks, 0 different | Jos's code against Simon's, for every codeword with one and two wrong bits |
| Lucho's own tests | 85837 checks, 0 wrong | His storage code |
| One module at a time (`modules/`) | `can_frame` 14, `diagnostics` 11, `command_check` 24, `tc_receiver` 23, `tm_sender` 28, `send_queue` 9, `telemetry` 16, `command_executor` 7, `fault_hook` 24, `wp4_store` 18, `serial_monitor` 11 checks, 0 failed | Each module with only the modules below it. A module that needs a higher one does not build |
| `test_logic` | 103 checks, 0 failed | The program without hardware: the reference frames A, B and C of the ICD, errors, timeouts, retries, a blocked bus |
| `test_storage` | 66 checks, 0 failed | The program with Lucho's code: a restart in every state, a power cut after every written byte, damaged memory |
| `test_usb_tests` | 20 checks, 0 failed | The USB tests themselves, with an EEPROM as slow as the real one |
| `test_real_program` | 39 and 6 checks, 0 failed | The whole sketch and the CAN check, with the real library and a simulated MCP2515 |

The simulated MCP2515 was written from the library source, so it cannot prove that the real chip works.

| Build for the Uno | Program memory (of 32,256) | RAM (of 2,048) |
| --- | --- | --- |
| Real program, with 8 MHz filled in as an example | 21,672 | 1,339 |
| USB tests | 25,596 | 1,255 |
| CAN check, with 8 MHz filled in as an example | 12,316 | 1,323 |

Built with Arduino CLI and AVR core 1.8.6. In simavr 1.6, a simulated ATmega328P, the real program leaves about 180 bytes of RAM free, and one line of text on the Serial Monitor takes about 1 ms. Measure again after every larger change.

### On the Uno, over USB

1. Set `WP3_BUILD` to `1` in `src/wp3_abhi/program/wp3_config.h`.
2. Open `wp3-arduino.ino` in the Arduino IDE, choose the board **Arduino Uno** and its port, and upload.
3. Open the Serial Monitor at 115200 baud and type a letter.
4. Set `WP3_BUILD` back to `0` afterwards.

| Letter | What it does | Result on the real Uno R3, 1 January 2027 |
| --- | --- | --- |
| `c` | Checks Hamming and CRC-16 | 7 of 7 (v1.5) |
| `s` | Shows the state of the storage | Ready (v1.5) |
| `p` | Prepares the storage. **Erases EEPROM addresses 0 to 287** | Done (v0.7) |
| `t` | Measures the save times, then restarts. **Writes to the storage** | Passed: 473, 378 and 30 ms (v0.7) |
| `a` | Runs the whole program through 23 tests. A small stand-in on the same Uno plays the STM32, and damages some of its frames on the way | 23 of 23, longest loop 396 ms (v1.5) |
| `w`, `x` | Lets the program hang, before or after a command has started | The watchdog restarted the board and the saved command was finished, both times (v1.5) |
| `v` | Shows every frame, or stops showing them | - |

In v0.7, `p` and `t` were in a separate sketch with the same checks. They have not run on the real Uno since.

These tests cover the page "Integration and verification" in part. No V-test is passed by them alone, because the test plan asks for the real links.

| V-test | Covered here | Still needs real CAN or both boards |
| --- | --- | --- |
| V-01/02 | Short commands and 100 characters | The way from the ground station |
| V-03/04 | Lost segment, lost ACK | Loss on a real bus |
| V-05/06/07 | One wrong bit, two wrong bits, wrong CRC, in frames that arrive damaged | The STM32 side |
| V-10 | Status request | Display at the ground station |
| V-13, V-17 | Restart after ACK_STORED and during PROCESSING | Restart while the real STM32 is waiting |
| V-15/16 | Lost ACK_STORED. RESULT_REQ returns the saved result | Lost DONE between STM32 and ground station |
| V-20/23 | Same ID with other content (`13`), old ID (`16`) | Busy (`07`) from the real STM32 |

### With the CAN module

Not done yet. Wiring for a loose MCP2515 module with TJA1050. Source: DomoticX; the Arduino core has the same pins for CS, SO, SI and SCK.

| Module | Uno |
| --- | --- |
| VCC | 5V |
| GND | GND |
| CS | D10 |
| SO | D12 |
| SI | D11 |
| SCK | D13 |
| INT | D2 |
| H, L | Leave open for step 3 |

1. Install the three Adafruit libraries that `ORIGIN.md` names.
2. Read the crystal on the module and fill it in as `WP3_CRYSTAL_HZ` in `wp3_config.h`.
3. Set `WP3_BUILD` to `2` and upload. "Step 1 OK" means that the wiring between Uno and module works. It does not prove the crystal value; that needs a second board on the bus.
4. Set `WP3_BUILD` to `0` and upload. The STM32 should see a heartbeat (`0x301`) every second.
5. For fault tests with the STM32, set `WP3_FAULT_INJECTION` to `1` and type a digit just before a command: 1 one wrong bit, 2 two wrong bits, 3 wrong CRC, 4 lost segment, 5 lost ACK, 6 lost ACK_STORED.

## Versions

- **1.5, the frozen reference (tag `wp3-reference-v1.5`):** the Serial Monitor tells which received frames were damaged, what was repaired and what the STM32 was asked to send again. The tests let the STM32 send damaged frames. What goes over the bus changes in one place only, the "last error" in the reports: it now also names damaged storage from the start (P-30) and a refused RESULT_REQ (P-33). One place for the counters, one for the refusals of `uno_node`, and the watchdog time moved to `board/`.
- **1.4:** every module that makes decisions is also tested on its own, in the order of the layers. No change in the program.
- **1.3:** four diagrams that explain the design. Errors in the other diagrams corrected, and time limits, requirements, tests and open points added to them. P-30 to P-32 added. No change in the program.
- **1.0:** the version that all further work builds on.
  - One folder per person and per job. The three separate test sketches became part of the main sketch (`WP3_BUILD`), so nothing is copied twice.
  - Values, counters and record types that Lucho's code already has are taken from it. Simon's code is read from `gs/`.
  - CAN starts before the storage. No change in what goes over the bus.
  - Diagrams of the program: every function that decides something is drawn, and a script compares them with the code.
  - Made in three commits, whose messages still say v1.0 (`c41c9fe`), v1.1 (`52f9f2e`) and v1.2 (`5ddd0fb`). The program is the same in all three. The tests on the real Uno ran on `c41c9fe`.
- **0.9:** documents rewritten for the reader of this repository. No change in the program.
- **0.8:** not published. Jos's codec is checked against Simon's, and Lucho's `putNumber()` and `crc16()` replace our own functions. The update script also takes Simon's code and works without `g++`. Watchdog time confirmed by measurement. `ORIGIN.md` added. No change in what the board sends.
- **0.7:** Jos's CRC-16 and Hamming code replaces our own. Update script.
- **0.6:** every value and rule names its source. `uno_node` split into smaller modules. Watchdog, USB test build, fault switches, CAN error counters read from the chip.
- **0.5:** target board changed from the Nano to the Uno R3.
- **0.4:** Lucho's WP4 draft connected, EEPROM functions, storage check. Nothing is received while a command is saved or executed.
- **0.3:** first check over USB, pins D10 and D2, measured build size.
- **0.2:** real library source in the tests, D4 output.
- **0.1:** program logic and computer tests.
