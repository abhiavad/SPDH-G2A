# WP3 firmware for the Arduino Uno R3 (Abhi)

Version 0.7, 30 December 2026. For review. Not pushed to the team repository.

This is the one WP3 code base. It grows into the final version; there is no separate test program.

| Read this | For |
| --- | --- |
| "How the code is organised" below | Which file does what, and in which order to read |
| `SOURCES.md` | What `[ICD 3.1 "..."]`, `[P-01]` and the other marks in the code mean |
| `CODE-STYLE.md` | How the code is written, and why |

## Status

**Written, and tested on a computer and on a simulated Uno processor. The three USB tests pass on a real Uno R3 (1 January 2027). Nothing has run on a real CAN bus yet.**

- Next: the USB tests on the Uno, steps 1, 2 and 2b under "How to test". They need no CAN module.
- The real program needs the CAN module and its crystal value (P-02).
- It refuses every command with NACK `0D` until the storage memory is prepared once with `storage_check`.
- It uses Jos's CRC-16 and Hamming code and Lucho's WP4 **draft**, both unchanged. Lucho's is a draft: his README says that Jos, Abhi and Simon have not confirmed its decisions yet.

| WP3 task | Status in v0.7 | Files in `src/` |
| --- | --- | --- |
| 1. MCP2515 setup | Written. Tested with the real library source and a simulated chip | `can_adafruit` |
| 2. CAN reception, ACK/NACK, reassembly | Written and tested | `tc_receiver` |
| 3. Hamming, CRC, command validation | Written and tested. Hamming and CRC-16 are Jos's code | `wp2/`, `can_frame`, `command_check` |
| 4. WP4 storage | Written and tested with Lucho's draft | `uno_eeprom.h`, `wp4_store`, `wp4/` |
| 5. The five commands and TEST_DATA | Written and tested | `command_executor`, `output_pin.h` |
| 6. Save and return the result | Written and tested | `tm_sender`, `uno_node`, `wp4_store` |
| 7. Heartbeat, diagnostics, bounded loop, reset recovery | Written and tested, with a provisional watchdog time (P-28) | `telemetry`, `uno_node`, `watchdog.h` |
| 8. Receive-side fault injection | Written and tested. Six faults, switched on with a digit (P-10) | `fault_hook` |

## Board

**Arduino Uno R3**, decided by Abhi on 30 December 2026. Whether the team agrees is not known yet.

- The ICD, the team README and the Notion pages still say Nano. They are listed in `handover/nano-to-uno-team-documents.md` in the project folder.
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

## Working with the code of the others

**Rule (Abhi, 30 December, D-05):** write as little new code as possible. If a teammate's tested code does the job, use it unchanged.

| From | Files | Copy in the sketch | Where WP3 calls it |
| --- | --- | --- | --- |
| Jos, `main`, `stm32-mbed/src` | `codec.h`, `codec.cpp` | `src/wp2/` | `can_frame.cpp`, one line in `command_executor.cpp`, and the USB test |
| Lucho, `wp4-fdir-draft`, `WP4-draft` | All `.h` and `.cpp` files | `src/wp4/` | `wp4_store` and `uno_eeprom.h` |

- **Why copies:** the Arduino IDE builds only files inside the sketch folder. `SOURCE.txt` next to each copy names the commit.
- Teammates' files are never edited here. All of WP3 is in the folder `wp3-arduino`, so pulls do not conflict as long as only you change this folder.

### First time: put WP3 in your clone

Windows, in **Git Bash**. It assumes that the clone is in `~/SPDH-G2A` and the zip in Downloads.

```
cd ~/SPDH-G2A
git fetch --all
git switch --no-track -c wp3-arduino origin/main
unzip ~/Downloads/wp3-arduino-v0.7.zip
git status --short
```

The last command must show only `?? wp3-arduino/`. Then save it on this computer:

```
git add wp3-arduino
git commit -m "Add WP3 Arduino firmware v0.7"
```

From now on, open the sketches from this folder. **Do not push yet.** After the Uno tests have passed:

```
git push -u origin wp3-arduino
```

This puts the code on GitHub in its own branch, `wp3-arduino`. It does not change `main`.

### After every update by Jos or Lucho

```
cd ~/SPDH-G2A/wp3-arduino
git switch wp3-arduino
git fetch --all
python tools/take_updates.py
```

If Windows does not know `python`, type `py`. The script reads `origin/main` and `origin/wp4-fdir-draft` directly, so you do not have to merge or change branches. It never commits or pushes. The lines under `RESULT` say what to do, for each teammate:

| Result | What to do |
| --- | --- |
| `our copy is the newest` | Nothing |
| `new version taken and tested` | `git add -A .` and `git commit -m "Take the newest WP2 and WP4 code"` |
| `new version taken, NOT TESTED` | This computer has no `g++`. Click **Verify** in the Arduino IDE for `wp3-arduino.ino`, `uno_check.ino` and `storage_check.ino`, then run the USB tests again. Commit when all is well. To undo: `git restore .` |
| `NEW VERSION DOES NOT FIT YET` | Nothing is broken: the old copy is back. The lines above it give the reason |
| `STOPPED: the copy was edited by hand` | `git restore src/wp2 src/wp4` |

`git restore .` also undoes your own changes in this folder that are not committed.

### What the design absorbs, and what not

| Change by a teammate | What happens |
| --- | --- |
| Cleaner code, other comments, another folder or branch name | Taken automatically |
| Jos: other results for any byte or codeword | Refused by the tests: his code is compared with a second version in `tests/own_codec` on every possible codeword |
| Lucho: another error code, size, slot or number of save tries | The build stops and says which one |
| Lucho: new layout version | The build stops. After you confirm it, old saved data is refused with NACK `0D` until you type `p` in `storage_check`. A saved command that was not finished is then lost |
| Lucho: other saved bytes with the same layout version | Only the computer tests notice it, not the Arduino IDE |
| Renamed or removed function | The build stops at that function. The file that calls it must be adapted by hand |
| `codec.h` or `fdir.h` renamed | The script stops. Change `TEAMMATES` in the script |
| Same functions, but another meaning | Noticed only if one of the tests covers it |

- **Tried** on 30 December in a local copy of the repository, with `main` at 6a44b6b and `wp4-fdir-draft` at b31d749, and with invented changes of the kinds above. This was on Linux. The script has not run on Windows yet.
- **Limit:** nothing warns you if you forget to run the script. The program then still works, with the older copies.

### Is Jos's code good enough for the Uno?

Yes. It builds unchanged and gives the same result as our own version for all 256 bytes, all 65,536 codewords and 5,000 random messages. In the simulated Uno processor:

| | Our own version | Jos's |
| --- | --- | --- |
| Program memory of the real program | 19,718 | 19,894 |
| RAM of the real program | 1,246 | 1,264 |
| Encode one byte | 111 µs | 141 µs |
| Decode one codeword | 108 µs | 111 µs |
| CRC of 104 bytes | 0.61 ms | 0.67 ms |

For 100 characters that is about 3 ms more to encode, against 250 ms that the ICD allows for one answer.

### What WP3 still writes itself, and why

| Part | Why nothing existing is used |
| --- | --- |
| CAN messages: receive, send, retry, telemetry | Nobody else has CAN code for the ICD yet. Jos's `main.cpp` still sends a test frame |
| Command check and execution | Lucho's code leaves both to the communication code |
| EEPROM functions `uno_eeprom.h` | Lucho's draft has only the interface. They use the Arduino EEPROM library |
| CAN chip | The Adafruit library does the work. Only the error counters are read directly, because its function for that is private |
| `put16` and `put32` in `can_frame` | Lucho's `putNumber` does the same as `put32`. Using it would tie all telemetry to his storage files, to save four lines |
| `icd.h` | Lucho's `config.h` has some of the same values, but not all. The build stops if they differ |
| `usb_partner` | It plays the STM32 in the USB test. Not part of the real program. Jos's real board replaces it |

## Provisional values and rules

Each one is marked with its number in the code. "Placeholder" means that no supplied file gives a value.

| No. | What | Now | Who decides | What to change |
| --- | --- | --- | --- | --- |
| P-01 | CAN speed. ICD says 125 kbit/s, STM32 `main.cpp` uses 500 | 125000 | Jos and Abhi | `CAN_BITRATE_BPS` in `wp3_config.h` |
| P-02 | Crystal of the CAN module | Placeholder: 0, CAN refuses to start | Abhi, read it on the module. The shop page of the loose module says 8 MHz, which is not proof | `WP3_CRYSTAL_HZ` |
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
| P-28 | Watchdog time | 4 s. Calculated from the EEPROM write time in the data sheet: at most 1.4 s for one loop | Abhi, after USB test 2b | `WATCHDOG_TIME` |
| P-29 | USB test build | Off (`0`). It must be `0` in the final version | Abhi | `WP3_USB_TEST` |

## Not written, and why

| Part | Waiting for |
| --- | --- |
| Final watchdog time | The watchdog itself is written (P-28). Its time was calculated, not measured. The line "Longest loop in ms" of test 2b gives the measured value. Keep the watchdog at least twice as long as three saves |
| INT pin | Nothing. The program asks the chip for frames in every loop, so it is not needed now |

## Storage: how it works with Lucho's code

- Lucho's code decides whether a command is new, a duplicate, stale or refused, and what happens after a restart. `wp4_store` only translates.
- **Preparing the memory:** `storage_check` writes the first empty record when a person types `p`. The program never does it itself.
- **IDs must keep going up.** The saved ID survives a power cut, so a ground station that starts again at `00` gets NACK `16`. Prepare the memory again to start over.
- **Saving "started" fails:** the command is not executed. It is tried again when the STM32 repeats the message, or after a reset.
- **Saving the result fails three times:** the Uno stays busy until a reset, then executes the command again (WP4's rule).
- **Finding the saved ID:** WP4 has no function for it, so `wp4_store` asks for the result of each ID until one is known. This works without a change by Lucho.
- **During a save the Uno does nothing else.** CAN frames that arrive then can be lost, and the retries must recover them.

**Differences between the draft and the WP4 page:** the page announces an example `nano_eeprom.h`, which is not in the draft; `src/uno_eeprom.h` was written instead. The page calls the settings file `wp4_config.h`; in the draft it is `config.h`.

## Findings in the Adafruit libraries

Supplied by Abhi: Adafruit MCP2515 0.2.1, Adafruit CAN 0.2.3 and Adafruit BusIO 1.17.4. `libraries/` holds unchanged copies of the files used, for the tests.

- They have settings for 125 and 500 kbit/s, for both 8 and 16 MHz crystals. They assume 16 MHz unless told otherwise.
- `parsePacket()` returns 0 for a frame without data. STATUS_REQ (`0x102`) is such a frame, so code copied from the receiver example would miss it. The adapter uses `packetId()` instead.
- `endPacket()` waits until the frame is sent or the chip reports an error, with no time limit. The MCP2515 data sheet says a failed frame stays pending and is sent again. It does not say clearly whether the chip reports an error when no other board answers. Test this early (V-08). If it hangs, the heartbeat stops too.
- They read two receive buffers. Frames that arrive during a long EEPROM save can be lost; the ICD retries must recover them.
- There is no public function for the CAN error counters. `can_adafruit.cpp` reads them from the chip itself (P-11).
- Adafruit CAN lists only `samd` boards in `library.properties`. The Uno is not one of them. The one part needed here (`CANController`) contains no board-specific code and compiles for the ATmega328.

## How to test

### On a computer

Needs `g++`. Run `sh tests/run_tests.sh`. Expected: `0 different` for Jos's code (75,796 checks), `0 failed` for the program (114), storage (70), library (41) and USB build (11) checks, and `0 wrong` for Lucho's tests. On Windows, run it in Git Bash.

- **Program tests:** all CAN bytes of ICD references A, B and C on the Uno side; the four ICD fault injection tests; every single and double bit error in every codeword; sequence, length, version, flag and timeout errors; duplicates; retries; recovery after a reset; a blocked bus.
- **Storage tests:** the program with Lucho's real code: a restart in every state, a power cut after every written byte of a command, damaged or unprepared memory, failed writes, every ID from `00` to `FE`, the EEPROM address limits and the exact saved bytes.
- **Library tests:** the real library source and the sketches with a simulated MCP2515. The simulation was made from the library source, so it cannot prove that the real chip works.
- **USB build tests:** the same series as step 2b, with an EEPROM that is as slow as in the data sheet. Longest loop: 459 ms.
- **Not covered:** real hardware and real CAN timing.

`python3 -I tests/check_citations.py <project folder>` checks the sources in the code.

| Build for the Uno | Program memory (of 32,256) | RAM (of 2,048) |
| --- | --- | --- |
| Real program, with 8 MHz filled in as an example | 19,894 | 1,264 |
| USB test build | 19,872 | 1,012 |

Built with Arduino AVR core 1.8.6 and avr-g++ 7.3, not with the Arduino IDE. In simavr 1.6, a simulated ATmega328, the USB test build passes 21 of 21 and recovers after both watchdog restarts. The real program uses at most 523 bytes of stack there, plus 34 bytes that the library reserves, which leaves about 227 bytes of RAM free. Measure again after every larger change.

### On the Uno, step 1: USB only

First choose **Tools > Board > Arduino AVR Boards > Arduino Uno**, and the port of the Uno under **Tools > Port**.

`bringup/uno_check/uno_check.ino`. Set the Serial Monitor to 115200 baud. Expected last line: `Passed 7 of 7`. It checks the Hamming and CRC-16 code of Jos against the ICD reference bytes on the real processor.

The first line must be `WP3 Uno check 2.0`. An older `uno_check` tests our own code, which is no longer used. `storage_check.zip` from v0.5 is still good: its test did not change.

### On the Uno, step 2: storage, USB only

`bringup/storage_check/storage_check.ino`, Serial Monitor at 115200 baud. Type a letter and press Enter:

1. `s` shows whether addresses 0 to 287 are in use, and changes nothing. Expected on an Uno that never used its EEPROM: `0`.
   - **More than 0, and `State: ready`:** `storage_check` or the firmware was used on this Uno before. You can type `p`.
   - **More than 0, and `State: not prepared, or damaged`:** an earlier sketch wrote there. Think about what this Uno was used for. Erasing is safe if you no longer need anything that such a sketch saved, such as settings, a calibration or measurements. The sketches themselves are not affected. If you need the data, or do not know, do not type `p`.
   - **`State: a command is not finished`:** a saved command is waiting. Do not erase it without finding out why.
2. `p` prepares the memory. This **erases** what is stored at these addresses, and cannot be undone. Addresses 288 to 1023 are not touched.
3. `t` saves, starts and finishes a message of 100 characters. Expected last line: `Passed`. The three `ms:` lines are the save times. Copy them.

This covers Lucho's three to-dos for Abhi on the WP4 page, except that the driver tried is ours.

### On the Uno, step 2b: the whole program, USB only

The real program runs, and a small stand-in on the same Uno plays the STM32. Step 2 must be done first. Leave D4 unconnected.

1. Open `wp3-arduino.ino`. In the tab or file `src/wp3_config.h`, change `#define WP3_USB_TEST 0` to `1`. Upload. No library is needed.
2. Open the Serial Monitor at 115200 baud. A list of letters appears. Wait 2 seconds.
3. Type `a`. After about 10 s the last lines are `Longest loop in ms: ...` and `Passed 21 of 21`. Copy everything.
4. Type `w`. The Uno hangs on purpose, right after it saved a command. After about 4 s it restarts by itself and prints `OK    After the restart: saved command done, D4 is high`.
5. Type `x`. The same, but it hangs right after "started" was saved.
6. Change the `1` back to `0`.

`v` shows or hides every frame, for the demo.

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

### On the Uno, step 3: with the CAN module

Not possible yet: Jos will lend his module. Its exact model and crystal are unknown until you have it. The table compares the two boards that were considered before.

**Which CAN board:** the loose module is recommended. Both have an MCP2515 and a TJA1050.

| | Loose module | Shield V3 |
| --- | --- | --- |
| Price at DomoticX | €4.16 | €11.53 |
| Connection | 7 wires | Plugs onto the Uno |
| CS and INT pins | Free to choose: D10 and D2 | Not stated in text. The shop only has a pinout picture, which was not readable for this check |
| Clash with D4 (output 0) | None | Not known. It has two user buttons, and the shop does not say on which pins |
| Crystal | 8 MHz in the page title. Read it on the module | Not stated |
| 120 ohm termination | Jumper J1 | Not stated |

If the shield is used anyway, find its CS, INT and button pins and its crystal value first. CS and the crystal can then be changed in `wp3_config.h`; a button on D4 would be a conflict with the ICD.

**Wiring** for the loose module, with USB unplugged:

| Module | Uno | Source |
| --- | --- | --- |
| VCC | 5V | DomoticX table |
| GND | GND | DomoticX table |
| CS | D10 | DomoticX table. SS in the Arduino core |
| SO | D12 | DomoticX table. MISO in the Arduino core |
| SI | D11 | DomoticX table. MOSI in the Arduino core |
| SCK | D13 | DomoticX table, ICD 3.4 and the Arduino core |
| INT | D2 | DomoticX table. Not used by the program yet |
| H, L | Leave open for this test | |

D4 stays free for output 0. Place jumper J1 (120 ohm) only when the module is at an end of the CAN cable. Compare the names printed on the real module with this table before connecting USB.

1. Install the three supplied libraries: **Sketch > Include Library > Add .ZIP Library...**
2. Read the crystal: `8.000` means 8 MHz, `16.000` means 16 MHz. Fill it in as `CRYSTAL_HZ` in `bringup/can_check/can_check.ino`, and upload it. "Step 1 OK" means that the wiring between Uno and module works. The loopback test cannot detect a wrong crystal value; that only shows with a second board on the bus.
3. Fill in the same crystal value as `WP3_CRYSTAL_HZ` in `src/wp3_config.h`, check that `WP3_USB_TEST` is `0`, and upload `wp3-arduino.ino`. The STM32 should see a heartbeat (`0x301`) every second with health `00`, or `02` if the memory is not prepared (step 2).
4. For fault tests with the STM32: set `WP3_FAULT_INJECTION` to `1` and type a digit in the Serial Monitor just before a command. 1 = one wrong bit, 2 = two wrong bits, 3 = wrong CRC, 4 = lost segment, 5 = lost ACK, 6 = lost ACK_STORED.

## Outside sources

Allowed by Abhi on 30 December (D-02). The exact quotes used are in `SOURCES.md`.

- [DomoticX: CAN bus wiring and examples](https://domoticx.net/docs/can-bus-informatie-voorbeelden/)
- [DomoticX: loose module](https://domoticx.net/webshop/can-bus-classic-20b-controller-module-5v-spi-mcp2515-8mhz-tja1050/) and [shield](https://domoticx.net/webshop/can-bus-classic-2-0b-arduino-shield-v3-mcp2515-tja1050/)
- [MCP2515 data sheet DS20001801K](https://cdn.sparkfun.com/assets/1/0/e/4/0/MCP2515-Family-Data-Sheet-DS20001801K.pdf)
- [Arduino: upload a sketch](https://support.arduino.cc/hc/en-us/articles/4733418441116-Upload-a-sketch-in-Arduino-IDE), [Uno R3 and R4 compared](https://support.arduino.cc/hc/en-us/articles/9350551575964-What-s-the-difference-between-UNO-R3-and-UNO-R4-boards), [install libraries](https://support.arduino.cc/hc/en-us/articles/5145457742236-Install-libraries-in-the-Arduino-IDE)
- Arduino AVR core 1.8.6 (Ubuntu package `arduino-core-avr`), for the pin numbers and the build

- [ATmega328P data sheet](https://cse.unl.edu/~carrick/courses/2012/236/atmega328_full_datasheet.pdf), for the EEPROM write time

## For the team

- Lucho: nothing is needed to continue. A function that returns the saved ID would replace the search in `wp4_store.cpp`.
- Jos: `codec.h` and `codec.cpp` are used as they are. Please keep the function names, or say when they change.

## Versions

- **0.7:** Jos's CRC-16 and Hamming code replaces our own, which stays only as a check in the tests. `tools/take_updates.py` replaces `take_wp4.py` and handles Jos's and Lucho's code. Steps for Windows and git. No change in what the board sends.
- **0.6:** every value and rule names its source. `uno_node` split into smaller modules, in Abhi's code style. Watchdog, USB test build, fault switches, CAN error counters read from the chip. `tools/take_wp4.py` brings in new WP4 versions. The ICD behaviour did not change: all tests of v0.5 still pass.
- **0.5:** target board changed from the Nano to the Uno R3. Files and names renamed, `nano_check` is now `uno_check`. No change in behaviour.
- **0.4:** Lucho's WP4 draft connected, EEPROM functions, storage check. The Nano no longer receives while it saves or executes: a repeated message could replace a waiting command.
- **0.3:** Nano check over USB, pins D10 and D2, wiring table, measured build size.
- **0.2:** real library source in the tests, D4 output, main sketch with storage switched off.
- **0.1:** program logic and computer tests.
