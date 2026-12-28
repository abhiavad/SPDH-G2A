# AE4901 Group 2A: ground station (PC side of the UART link)

Python program that sends telecommands (TCs: commands) from the laptop to the STM32 and follows the team's Interface
Control Document (the "ICD"). It:

* wraps every packet in a Hamming(13,8) code (corrects 1 flipped bit, detects 2) and a CRC-16 checksum;
* sends one command at a time and waits for two replies: `ACK_STORED` ("command received and saved, not run yet") and
  `DONE` ("command finished, with its result"). A `NACK` is a rejection with a two-digit reason code (`01` = wrong CRC,
  `02` = bit errors that cannot be corrected);
* resends when a reply is missing, then asks `RESULT_REQ` ("what happened to command N?");
* numbers every command with a `MSG_ID` (one byte, 00 to FE, never reused);
* can corrupt its own packets on purpose (fault injection) and logs every byte.


Python 3.9 or newer. The only outside package is `pyserial`, and only for a real port (`python -m pip install pyserial`).

---------------------------------------------------------------------------------------------------

## 1. Five minutes, no hardware

```
python -m pip install pytest              # only for the tests; --sim needs nothing else
python -m pytest -q                       # all tests; expect "passed", no failures
python -m gs.console --sim                # practise against a virtual STM32
```

At the `gs>` prompt type `ping`, then `set_output 0 1`, then `state`, then `quit`. You will see every packet
sent and received, the state machine moving, and a closing line `=> success`.

Run one ready-made scenario (a script of commands with expected results; all 15 are listed in section 4):

```
python -m gs.console --sim --fast --script scenarios/03_double_bit_same_codeword.txt
```

`--fast` uses virtual time, so a 60 s timeout costs nothing. Exit code 0 means every `expect` line passed.

---------------------------------------------------------------------------------------------------

## 2. First test on the real board (follow in order)

| # | Do this | You should see |
|---|---|---|
| 1 | Firmware (ask the STM32 team to confirm): USART3 on pins PD8 (TX) and PD9 (RX), 115200 baud, 8 data bits, even parity, 1 stop bit. In HAL that is `WordLength = UART_WORDLENGTH_9B` with `Parity = UART_PARITY_EVEN`, because HAL counts the parity bit as part of the word. Flash it, then press the black RESET button. Plug the laptop into the board's ST-LINK USB socket. Close CubeIDE's serial console, PuTTY, Tera Term and anything else that could hold the COM port. | A new COM port: Windows Device Manager, "Ports (COM & LPT)"; Linux `ls /dev/ttyACM*`. |
| 2 | `python -m gs.console --list-ports` | One line per serial port; yours ends with `<-- ST-LINK`. Write down its name (Windows `COM5`, Linux `/dev/ttyACM0`; yours will differ). No such line: see section 7, row "`--list-ports` shows no line". |
| 3 | `python -m gs.console --port COM5` (use YOUR port name from step 2) | A line starting `link: COM5   next MSG_ID 00` (more text may follow), then the `gs>` prompt. No traceback. Wait 1 second before step 4. |
| 4 | `ping` | `TX TC id=00` with bytes `02 01 00 00 01 10 07 98 4D 03`, then `RX ACK_STORED`, `RX DONE ... PING: pong`, `=> success`. |
| 5 | `set_output 0 1` | TX bytes `02 01 01 00 03 00 1E 00 00 10 07 DE A2 03`, then success. |
| 6 | `test_data A1bZ` | TX bytes `02 07 02 00 04 14 84 13 04 06 18 05 50 63 89 03`, DONE with the right length and CRC. |
| 7 | `fault single_bit type=TC` then `ping` | A `FAULT INJECTED` line and the corrupted bytes. The STM32 should correct the bit and answer normally (no NACK, no resend). |
| 8 | `fault double_bit type=TC codeword=0 bit=0 bit2=5` (flips two bits inside one Hamming block, called a "codeword", so the STM32 cannot repair them), then `set_output 0 1` | `RX NACK ... 02`, the GS resends the same MSG_ID, then success. |
| 9 | `quit`, then open the newest file in `logs/` (every run writes one; `--no-log` skips it) | One JSON line per event; packet lines carry `encoded_hex` (clean) and `sent_hex` (what really went out). |

If step 4 gives no `RX` line at all, go to section 7 ("No reply").

The TX bytes in steps 4 to 6 are the reference packets from ICD section 3.6. They match only if step 3 says
`next MSG_ID 00` and you type steps 4, 5, 6 in that order in one session (the MSG_ID is the 3rd byte and is part of the CRC).
After a restart the 3rd byte and the CRC differ and that is fine. If the bytes differ on a fresh start, stop and tell
the team: the program and the ICD disagree. (`tests/test_codec.py` checks the same bytes without hardware.)

---------------------------------------------------------------------------------------------------

## 3. Console commands

Each line is one transaction (one command and its replies). The console waits until it ends as success, failure, or
UNCERTAIN ("the GS cannot tell whether the STM32 ran the command", see section 5), then prints a line starting `=>`.

| Command | Meaning |
|---|---|
| `ping`, `get_status`, `get_fault_counters` | commands without parameters |
| `set_output <id> <0\|1>`, `get_output <id>` | output commands |
| `test_data <text>` | TEST_DATA, 1 to 100 characters from `A-Z a-z 0-9` |
| `tc <hex bytes>` | any TC payload, command byte first: `tc 03 00 01` is `set_output 0 1`. Use this to try a command that has no named shortcut yet. |
| `status` | STATUS_REQ (MSG_ID FF); prints the housekeeping TM |
| `msg <type> <id> [hex]`, `raw <hex>` | bring-up only: send any packet type / any MSG_ID (both in hex), or exact bytes. They bypass the state machine: no retries, no timers, the reply is shown but not acted on. `msg 08 00` is RESULT_REQ for id 00. |
| `state` | current state, MSG_IDs, counters, armed faults |
| `wait [s]`, `listen <s>` | keep waiting for the pending transaction (with nothing pending it just repeats the last outcome) / just receive |
| `sim <knob>=<value>` | `--sim` only: change the virtual STM32. `go_silent=1` = never answers (scenario 11); others: `done_delay`, `ack_delay`, `lose_ack_stored_n`, `lose_done_n`, `busy_for=+5` (busy for the next 5 s), `corrupt_reply` |
| `executed`, `not_executed`, `abandon`, `requery`, `resend` | decisions after UNCERTAIN (section 5) |
| `go_ahead`, `cancel` | decisions after NACK 12 (STM32 storage full) |
| `fault ...`, `hex on\|off`, `log`, `help`, `quit` | `fault`: section 4 |

Mistakes (wrong number of arguments, a character outside `A-Z a-z 0-9`, unknown command) print one line and send
nothing; no MSG_ID is used up.

Useful startup options:

| Option | Meaning |
|---|---|
| `--port COM5` / `--port auto` | real port / first port with the ST vendor ID |
| `--sim`, `--fast` | virtual STM32, virtual time |
| `--state PATH` | where MSG_IDs are kept (default `state/gs_state.json` in the project folder, wherever you start from; the startup line prints the full path). With `--sim` IDs live in memory only, unless you give `--state PATH`: use that to practise crash recovery and `[session_exhausted]` without hardware. |
| `--new-session` | forget all used MSG_IDs (asks for `YES`, or add `--yes`; do it only after resetting BOTH boards) |
| `--log-dir DIR`, `--no-log`, `--quiet` | log folder (default `logs/` in the project folder) / no log / do not print raw hex |
| `--fault "single_bit type=TC id=1"` | arm a fault at start (repeatable) |
| `--do "ping" --do "set_output 0 1"` | run these lines and exit |
| `--script FILE` | run a scenario file; exit code 0 = every `expect` line passed, 1 = at least one failed |

---------------------------------------------------------------------------------------------------

## 4. Fault injection (work-package tests)

Faults are applied to the Hamming-coded packet after encoding and before the UART write, so the log keeps both
the clean bytes (`encoded_hex`) and the corrupted bytes (`sent_hex`).

```
fault <kind> [type=TC] [id=0A] [attempt=1] [times=1] [codeword=0] [bit=3] ...
kinds: single_bit  double_bit  bad_crc  bad_framing  lose_message  lose_reply  duplicate  delay
fault list | fault clear | fault disarm <n> | fault off | fault on
```

* A fault fires once by default (`times=1`), on the first matching packet, so the automatic resend goes out clean.
  `times=3` fires on the next three matching packets, `times=always` on all of them. Narrow it with
  `type=TC` (or `type=01`), `id=0A`, `attempt=2` (only the second send of that packet). `id=` and `type=` are
  HEX, as printed on screen (`id=10` is MSG_ID 0x10); `attempt=`, `codeword=` and `bit=` are decimal. A misspelled option is refused.
* `double_bit` flips two bits in the SAME codeword (default) so the STM32 cannot correct it and must answer NACK 02.
  Two bits in different codewords are both corrected (scenario 04).
* `lose_reply`, and `single_bit where=rx`, act on what the STM32 sends back (tests the GS timers and decoder).
* A fault that cannot apply is skipped silently and stays armed (a bit flip on `status`, which has no payload; `fault list` shows `fired=0/1`).

Ready-made scenarios in `scenarios/`, each runnable with `--sim --fast --script`:

| File | What it shows |
|---|---|
| 01 | the ICD reference commands, no faults |
| 02 | single-bit error: corrected, no retry |
| 03 | double-bit error: NACK 02, resend, success |
| 04 | two bits in two codewords: both corrected |
| 05 | bad CRC: NACK 01, resend |
| 06 | lost command: 2 s timeout, resend |
| 07 | lost ACK_STORED: resend, STM32 answers "already stored", executed once |
| 08, 09 | lost DONE (STM32 side / GS side): RESULT_REQ |
| 10 | STM32 busy (NACK 07): wait and retry |
| 11 | STM32 silent: UNCERTAIN, new commands blocked |
| 12 | reconcile with `resend` |
| 13 | corrupted reply |
| 14 | bit flip in a reply, corrected by the GS |
| 15 | the maximum TEST_DATA (100 characters, 208-byte packet) |

---------------------------------------------------------------------------------------------------

## 5. What happens to one command, and what UNCERTAIN means

```
 submit -> send TC -> wait ACK_STORED (2 s) --ok--> wait DONE (5 s) --ok--> success / failure
                         | no answer: resend identical packet (same MSG_ID), 4 sends in total
                         | NACK 01/02/03/04/09/0B: resend;  NACK 07 busy: wait 2 s, resend;  NACK 12: ask operator
                         v
                      ask RESULT_REQ (same MSG_ID), up to 3 times, 2 s each, 60 s overall  --> else UNCERTAIN
```

A silent STM32 therefore ends UNCERTAIN after 14 s: sends at 0, 2, 4, 6 s, then RESULT_REQ at 8, 10, 12 s, and a
last 2 s wait. (The 60 s limit only matters when the STM32 keeps answering `busy`.)

**UNCERTAIN** means: the GS cannot find out whether the STM32 executed the command. It does NOT mean it failed.
While UNCERTAIN, new commands are refused (`[blocked]`) so a second command cannot run on top of an unknown one.

Decide with the person who can see the board (LED, Nano output, STM32 debugger), then type one of:

| Typed | Use when |
|---|---|
| `requery` | try RESULT_REQ again (the link may be back) |
| `executed` / `not_executed` | you looked at the hardware and know; this is only written to the log |
| `abandon` | clear the block, claim nothing |
| `resend` | send the same command again under a NEW MSG_ID (every current command is safe to repeat) |

If the GS is closed or crashes in the middle of a command, the command and its MSG_ID are already saved in
`state/gs_state.json`. On the next start the GS asks the STM32 for the result with RESULT_REQ; it never
silently sends the command again.

MSG_IDs run 00 to FE, are saved before the first send, and are never reused. FF is reserved for STATUS_REQ.
After FE the GS refuses new commands until a new session is started with `--new-session` (and both boards cleared).

Timers (all in `TimingConfig` in `gs/transaction.py`; the ICD does not define the start points, so these are our reading):
ACK_STORED 2 s, DONE 5 s, RESULT_REQ reply 2 s, busy back-off 2 s, give up after 60 s.

---------------------------------------------------------------------------------------------------

## 6. Files

| Path | What it is |
|---|---|
| `gs/console.py` | the program you run; parses what you type |
| `gs/runtime.py` | the loop: read bytes, parse, apply faults, ask the engine, write bytes, log |
| `gs/transaction.py` | the engine: ICD rules (timers, retries, MSG_ID, UNCERTAIN). No serial port inside. |
| `gs/messages.py` | build commands, decode DONE / ACK / NACK / housekeeping |
| `gs/codec.py` | Hamming, CRC, packet encode/decode, stream parser |
| `gs/faults.py` | fault injector |
| `gs/link.py` | serial port (`SerialLink`) and in-memory links |
| `gs/sim_stm32.py` | virtual STM32 (`--sim`) |
| `gs/logger.py` | JSONL log and CSV export |
| `scenarios/` | test scripts with `expect` lines |
| `tests/` | pytest suite; no hardware needed |
| `docs/REPORT.md` | how to use, verify and modify this before the first hardware test; open questions for the STM32 team |
| `state/gs_state.json` (created) | next MSG_ID and the pending transaction. Keep it; do not hand-edit. Git-ignored. |
| `logs/*.jsonl` (created) | one file per session. Git-ignored. |

Log to spreadsheet: `python -c "from gs.logger import export_csv; print(export_csv('logs/<file>.jsonl'))"`.

---------------------------------------------------------------------------------------------------

## 7. Where it can go wrong, and how to fix it

| Symptom | Likely cause | Fix |
|---|---|---|
| `pySerial is not installed` | The Python package that talks to COM ports is missing | `python -m pip install pyserial` |
| `wrong 'serial' package installed` or `no attribute 'Serial'` | You installed a different package called `serial` | `python -m pip uninstall serial`, then `python -m pip install pyserial` |
| `cannot open COM5: ... could not open port ... No such file or directory` | the port name is wrong (`COM5` is only an example) | Run `--list-ports` and use the name it prints: `COMn` on Windows, `/dev/ttyACM0` on Linux. |
| `cannot open COM5: ... Access is denied` | another program holds the port | Close CubeIDE, PuTTY, Tera Term, a second console. Unplug and replug the board if it persists. |
| Linux: `Permission denied: '/dev/ttyACM0'` | Your user is not allowed to open serial devices | Ubuntu/Debian/Fedora: `sudo usermod -aG dialout $USER`, then log out and in again (Arch: group `uucp`). If the port opens but the board stays silent, ModemManager (a Linux service that probes new serial devices) may be using it: `sudo systemctl stop ModemManager` for the test. |
| `--list-ports` shows no line ending `<-- ST-LINK` | The USB cable only carries power, or it is in the wrong USB socket, or (Windows 7/8) ST's driver is not installed | Use a data cable in the ST-LINK socket. Windows: Device Manager > "Ports (COM & LPT)" should list "STMicroelectronics STLink Virtual COM Port (COMn)". If the board sits under "Other devices" with a yellow mark, install ST's driver STSW-LINK009 (st.com/en/development-tools/stsw-link009.html). Linux: `ls /dev/ttyACM*`. |
| `TX` lines appear, no `RX` line ever, the command ends UNCERTAIN | The STM32 does not answer: its firmware is not running, it uses a different USART than the one wired to the ST-LINK (USART3), or you opened the wrong COM port | Work through "No reply" below, in order. |
| `RX NOISE: n byte(s) without a start byte` | Bytes arrive but they are not our packets: the STM32 and the GS disagree on baud or parity, or the board keeps restarting | Ask the STM32 team to check: 115200 baud, `WordLength = UART_WORDLENGTH_9B`, `Parity = UART_PARITY_EVEN`, 1 stop bit. With `UART_WORDLENGTH_8B` plus even parity the STM32 gets only 7 data bits per byte, so bytes of 0x80 and above arrive damaged. On the laptop keep `--parity E` (the default). |
| `RX REJECTED (...)` lines | corrupted reply: bad CRC, Hamming error, or framing | Occasional: harmless, the GS retries. Every time: check baud and the cable; compare with the ICD reference bytes. |
| `NACK 01` on every command | a fault you left armed (`fault list`), or the STM32 computes a different CRC | `fault clear`, then compare TX bytes with section 2 step 4-6. CRC covers TYPE, MSG_ID, LENGTH and the original (not Hamming-coded) payload. |
| `NACK 02` on every command | a fault you left armed (`fault list`), bit errors on the wire, or the STM32 decodes Hamming differently | `fault clear` first, then check baud and parity; test `ping` (1 byte payload) vs `set_output 0 1`. |
| `NACK 16` (UNKNOWN_OR_STALE_ID) or `NACK 13` (ID_CONFLICT) right after you started | The STM32 and the GS disagree about which MSG_IDs were used: the STM32 was reset but the GS still has a pending command, or the GS state file is new but the STM32 remembers old IDs | Decide with section 5, then reset both sides together. Do not delete `state/gs_state.json` on its own; after `--new-session` reset the STM32 as well. |
| `[blocked] submit refused` | state is UNCERTAIN or WAIT_OPERATOR | Type `state`, then a decision: section 5 (UNCERTAIN: `requery executed not_executed abandon resend`) or section 3 (`go_ahead`, `cancel` after NACK 12). |
| `[session_exhausted]` | MSG_ID FE was used | Reset both boards, then start with `--new-session`. |
| `ERROR: ID store ... unreadable` or `damaged` | `state/gs_state.json` is damaged (half-edited, wrong content) | Restore it from backup. Only if you know the boards are cleared: delete it or use `--new-session`. The GS refuses to guess because a reused ID could be mistaken for an old command. |
| `ERROR: cannot use the state file ...`, `ERROR: cannot create the log in ...` or `FILE ERROR` | cannot write `state/` or `logs/` | Check permissions and disk space; choose another `--log-dir`, or `--no-log` for a quick test. Keep the project out of OneDrive/Dropbox sync folders. |
| `LINK LOST` | USB unplugged, laptop slept, board reset | Replug, restart the console. A transaction in progress is saved; the GS resolves it with RESULT_REQ. |
| A reply shows up after you already gave up on the command | it was just late | Harmless: the GS ignores a reply that does not match the pending MSG_ID and prints `[wrong_id]`. |
| You pressed `Ctrl-C` while the console was waiting | The wait stopped, but the command is still pending | Type `wait` to keep waiting, or `state` to see what is pending. |

### No reply: check in this order

1. The right port? Unplug the board, run `--list-ports`, plug in, run again: the new line is yours.
2. Is the firmware running and the UART initialised at 115200, 8 data bits, even parity, 1 stop bit?
3. Run `python -m gs.console --port COM5` and `ping`. If `RX NOISE` appears, bytes arrive: it is baud/parity.
   If nothing at all appears, the STM32 is not transmitting: the firmware is not running, it uses a USART other than USART3 (PD8/PD9), or the solder bridges SB5/SB6 on the board were changed. A second option: connect an external USB-to-serial adapter (3.3 V levels, TX to RX, RX to TX, GND to GND) to the pins of the USART the firmware uses, and give its port to `--port`.
4. Opening a COM port can restart some boards (not expected on the NUCLEO-F446ZE, see section 9). The GS sets DTR and
   RTS low before it opens the port. If the firmware restarts each time you start the console, wait a second after the
   prompt appears before the first command, and tell the team.
5. Firmware side (ask the STM32 team): with the STM32F4 HAL in interrupt mode, reception carries on after a parity,
   framing or noise error (the HAL calls `HAL_UART_ErrorCallback`). It stops after an OVERRUN error (a new byte arrived
   before the previous one was read) until `HAL_UART_Receive_IT` is called again. Ask the team to call it again inside
   `HAL_UART_ErrorCallback`. (Checked in the STM32F4 HAL source only; other HAL versions may differ.)

---------------------------------------------------------------------------------------------------

## 8. Extending

* New command, quickest way: try it with `tc <hex>` first; no code change.
* Make it a named command: add it to `Command` in `gs/codec.py`, its parameter count to `_PARAM_COUNT` in
  `gs/messages.py`, a line in `NAMED` in `gs/console.py`; if the simulator should answer it, add it to `_execute` in
  `gs/sim_stm32.py`; then add a scenario file and run `python -m pytest -q`.
* Change a timer: edit `TimingConfig` in `gs/transaction.py` (scenarios use virtual time, so they keep working).
* More faults: `FaultInjector.arm` in `gs/faults.py`; every fault has a record in the log.

## 9. Not verified on hardware

`SerialLink` has only been tested with a fake `serial` module (no pySerial was available where this was written).
Everything marked below is a belief to check on the real board:

* Does the ST-LINK virtual COM port pass 8E1 (even parity, 8 data bits) through to the STM32? ST's board manual (UM1974)
  does not say; a forum answer says the ST-LINK follows the settings of the PC, but that is an opinion. Test: `ping`
  works with the default `--parity E`. If it does not, ask the STM32 team to switch to 8N1 for one test and run with
  `--parity N` on the laptop. If that works, the parity does not get through the ST-LINK.
* Does opening the port reset the STM32? UM1974 describes only a TX/RX pair (USART3) between ST-LINK and STM32 and never
  mentions DTR or RTS, so a reset is not expected. Not tested. Test: start the console and watch whether the firmware
  restarts (LED pattern or boot message).
* Port names and permissions on your laptop.

The engine's behaviour in cases the ICD does not describe is listed with open questions in `docs/REPORT.md`.
