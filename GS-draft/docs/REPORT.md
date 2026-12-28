# Ground station: how to use it, how to verify it, how to change it (before the first hardware test)

Read this once, in order, after `README.md` sections 1 and 2. Nothing here has been run with real hardware; section 7 says what is therefore unchecked.

---------------------------------------------------------------------------------------------------

## 1. What you have

A Python ground station for the laptop-to-STM32 link. It is built in three layers so you can change one
without touching the others:

```
 you type          gs/console.py      parse text, print results, run scenario scripts
    |
    v
 the loop          gs/runtime.py      read bytes -> parse -> inject faults -> engine -> write bytes -> log   (one thread)
    |
    v
 the rules         gs/transaction.py  ICD timers, retries, MSG_ID, UNCERTAIN. No serial port, no clock inside.
 the bytes         gs/codec.py        Hamming(13,8), CRC-16, packet build/parse, stream parser
```

The engine never touches the serial port or the clock. You give it the current time and the packets that arrived; it
returns a list of things to do (`Send`, `Notify`, `StateChange`). That is why every ICD rule can be tested in
milliseconds against the virtual STM32 (`gs/sim_stm32.py`) with no cable.

---------------------------------------------------------------------------------------------------

## 2. Where to start verifying that it is what you asked for

Do these in order. Total time about 20 minutes, no hardware.

| # | Command | What it proves | Pass means |
|---|---|---|---|
| 1 | `python -m pytest -q` | everything below still holds | a last line `N passed` (247 when this was written) and no `failed` |
| 2 | `python -m pytest tests/test_codec.py -v` | Hamming and CRC match every byte string in ICD 3.6 (`00->0000`, `41->1484`, CRC `29B1`, the 208-byte and 62-byte packets, the fault-injection examples) | all green |
| 3 | `python -m gs.console --sim --do ping --do "set_output 0 1" --do "test_data A1bZ"` | the three reference packets leave the program byte-for-byte | TX lines show `02 01 00 00 01 10 07 98 4D 03`, `02 01 01 00 03 00 1E 00 00 10 07 DE A2 03`, `02 07 02 00 04 14 84 13 04 06 18 05 50 63 89 03` |
| 4 | `python -m gs.console --sim --fast --script scenarios/03_double_bit_same_codeword.txt` | fault injected AFTER encoding; STM32 answers NACK 02; GS resends the same MSG_ID | `N/N checks passed` |
| 5 | run all scenarios: `python -m pytest tests/test_scenarios.py -v` | the ICD cases (lost message, lost ACK, lost DONE, busy, silent STM32, corrupt reply) | 16 passed (15 scenarios + a count check) |
| 6 | `python -m gs.console --sim` then `sim go_silent=1`, `ping`, `state`, `ping`, `abandon` | UNCERTAIN blocks the next command and the operator can clear it | second ping prints `[blocked]` |

Your original requirements, and where each lives:

| Requirement | Where it is implemented | Where you see it working |
|---|---|---|
| Python interface where you choose what to send | `gs/console.py` (`tc <hex>` sends any payload) | `tc 03 00 01` at the prompt |
| Packet format: start byte, TYPE, MSG_ID, LENGTH, payload, CRC, end byte; Hamming(13,8) (corrects 1 bit, detects 2) | `gs/codec.py` | step 2 |
| CRC-16/CCITT-FALSE checked against the ICD | `gs/codec.py::crc16_ccitt_false` | step 2 (`29B1`) |
| One outstanding command, persistent MSG_ID | `gs/transaction.py` + `state/gs_state.json` | restart the console (with `--port`, or `--sim --state FILE`): IDs continue |
| ACK_STORED, NACK, retries, RESULT_REQ | `gs/transaction.py` | scenarios 03 to 11 |
| Decode and log DONE, housekeeping, counters | `gs/messages.py`, `gs/logger.py` | `status`, `get_fault_counters`, `logs/*.jsonl` |
| Fault injection: single bit, double bit, bad CRC, lost message / ACK | `gs/faults.py`, applied in `gs/runtime.py::_send` | scenarios 02 to 09, 14 |
| Corrupt the Hamming-coded payload AFTER encoding, BEFORE the UART write | `Runtime._send` calls `injector.apply_tx` then `link.write` | log: `encoded_hex` differs from `sent_hex` |

---------------------------------------------------------------------------------------------------

## 3. Exact use, day one

**At the desk (no hardware)**
1. `python -m pip install pytest pyserial`, then `python -m pytest -q`.
2. Do section 2 steps 3 to 6 once, to see what a good run looks like.

**With the board**: README section 2, steps 1 to 9. Bring: the ICD, a second person who can see the board
(LED or debugger) for UNCERTAIN decisions, and the firmware UART settings (baud, word length, parity, which USART).

**What to send back to the STM32 team afterwards**: the newest `logs/*.jsonl` and the answers to section 6.

---------------------------------------------------------------------------------------------------

## 4. Changing it fast: do not start by editing code

Cheapest first. After EVERY change run `python -m pytest -q` (1 s) and the scenario that matches.

| You want to | Do this | Edit code? |
|---|---|---|
| Send a command that has no shortcut | `tc <hex>` (CMD byte first) | no |
| Try a failure | `fault ...`, `sim ...` at the prompt | no |
| Make the failure repeatable | copy a scenario in `scenarios/`, edit the lines, add `expect` lines | no |
| Change baud or parity | `--baud`, `--parity` | no |
| Change a timer | `TimingConfig` in `gs/transaction.py` | 1 number |
| Name a new command | `Command` in `gs/codec.py`, `_PARAM_COUNT` in `gs/messages.py`, `NAMED` in `gs/console.py`, the command-length table in `SimStm32._validate` AND its `_execute` in `gs/sim_stm32.py`; add it to `HELP` in `gs/console.py` and to README section 3. Anything in `Command` is also treated as safe to `resend` after UNCERTAIN. | 5 small edits |
| Retry a different set of NACK codes | `_NACK_POLICY` in `gs/messages.py` | 1 line per code |

### Decisions the ICD does not settle (our reading, and the one line to change)

If the STM32 team answers differently, these are the places:

| Our reading | Where | Change to |
|---|---|---|
| ACK_STORED wait is 2.0 s | `TimingConfig.ACK_STORED` | 2.2 if the STM32 also discards after exactly 2 s |
| DONE wait of 5 s starts at ACK_STORED | `GsEngine._wait_done` | start at send: add a `sent_at` field set in `_send_tc` (do NOT use `t.started_at`: it is the FIRST send, and the wait is also entered after a busy NACK to a RESULT_REQ, which then floods RESULT_REQs) |
| RESULT_REQ reply wait is 2 s, 3 tries | `TimingConfig.RESULT_REQ`, `MAX_RESULT_REQS` | |
| NACK 04 is retried; 05, 06, 0A, 0F, 15 end the command (refused, before storage); every other code goes UNCERTAIN | `_NACK_POLICY` in `gs/messages.py` | |
| An undefined DONE result code goes UNCERTAIN | `_on_done` last branch | `unknown_result` and IDLE |
| A restarted GS never re-sends the command; it asks RESULT_REQ (the operator can `resend`) | `GsEngine.start` | re-send if `not t.stored` (3 tests pin the current behaviour and will fail) |
| After a FRAMING error the stream parser drops ONE byte and rescans (after a Hamming/CRC error with good framing it drops the whole packet) | `StreamParser._drain` in `gs/codec.py` | wait for the 2 s timeout |
| MSG_ID is saved before the first send | `GsEngine._start_txn` | |

---------------------------------------------------------------------------------------------------

## 5. First hardware test

Follow README section 2 (steps) and section 7 (troubleshooting). Two extra checks come after step 9:

1. Type `test_data ` followed by 100 letters or digits. This sends the largest packet (208 bytes, scenario 15).
2. Unplug the USB cable while a command is waiting for its reply. Expect `LINK LOST`. Plug in, restart the console:
   it asks the STM32 for the result of that command and prints `[recovered]`.

---------------------------------------------------------------------------------------------------

## 6. Questions for the STM32 developers (Jos, Alberto)

The GS had to guess on each of these. Each answer changes one line (section 4).

1. Can the STM32 tell "this ID was never stored" from "this ID is unknown or stale" (NACK 16)? If not, the GS can never prove a command was not executed and every silent loss ends UNCERTAIN.
2. When does the DONE timer (5 s) start, at the send or at ACK_STORED? How long should the GS wait for a RESULT_REQ reply?
3. The ICD says the STM32 discards a partly received packet after 2 s and the GS waits 2 s for ACK_STORED. Should the GS wait slightly longer (2.2 s)?
4. Retry table gaps: NACK 04, 05, 06, 0A, 0F, 15 (and 08, 0C, 0D, 0E, 10, 11, 14 on a first attempt): retry or not?
5. If a duplicate TC arrives after the command has finished, does the STM32 send ACK_STORED status 01 only, or also the DONE again?
6. After a corrupted packet, does the STM32 send NACK 01/02/04, or stay silent until its 2 s timeout? The GS resynchronises by dropping one byte at a time; is that compatible with how the STM32 resynchronises?
7. Which TYPEs may have an empty payload? What does STATUS_REQ with an ID other than FF do? What happens on an unknown TYPE?
8. NACK 12 (storage full): how does the GS learn that space is free, and does the attempt budget restart?
9. What does the STM32 return for a higher ID while an earlier command is unfinished (07 or 03)? For a lower ID (16 or 13)?
10. DONE result 04: does the STM32 resend it when asked, and how does it leave that state?
11. After MSG_ID FE, how is "cleared history" signalled to the GS?
12. UART: is the firmware set to USART3 on PD8/PD9 (the pins the NUCLEO-F446ZE wires to the ST-LINK by default), 115200 baud, `WordLength = UART_WORDLENGTH_9B`, `Parity = UART_PARITY_EVEN`, 1 stop bit? Is the receive started again in `HAL_UART_ErrorCallback` after an overrun error? (Whether the ST-LINK passes parity through, and whether opening the port resets the board, we test ourselves: README section 9.)
13. The ICD (line 22) mentions a "final result ack" from the GS. No packet type exists for it and the GS sends nothing after DONE: is anything needed?
14. Unknown command: DONE result 01 or NACK 06 (or 15)? The GS treats them differently (06 and 15 end the command as refused; DONE 01 ends it as unsupported).
15. Does the STM32 keep its MSG_ID history across its own reset, and does it send housekeeping by itself over this UART?
16. How does an operator clear a DONE-04 state on the board (the GS clears its own block locally, the board keeps answering NACK 07)?
17. After NACK 12 the GS's `go_ahead` gives a fresh budget of 4 attempts; the ICD says 4 attempts in total. Acceptable?

---------------------------------------------------------------------------------------------------

## 7. What was NOT verified, and what that means

* **No hardware, no pySerial.** `SerialLink` was tested only against a fake `serial` module. README section 9 lists what that leaves open.
* **Not run on Windows.** Saving `state/` and `logs/` is the part most likely to misbehave there; see README section 7, row `FILE ERROR`.
* **The simulator is our reading of the ICD, not the STM32.** A scenario that passes proves the GS follows the
  ICD as we read it; it does not prove the board does. The simulator cannot produce NACK 12 or NACK 03, DONE
  results 01 to 04, or an STM32 reset.
* **Other ground-station projects were compared at documentation level only** (tmtccmd, Yamcs, COSMOS), not by reading
  their source. Adopted: DTR/RTS low before opening the port, one verdict line per command, every wait ends in a
  result, loss of the port is treated as UNCERTAIN. Left out on purpose: their server, GUI and multi-service machinery.

---------------------------------------------------------------------------------------------------

## 8. How this was checked, what was found, what is still open

Ten review agents worked on this code with different jobs, plus the test suite (247 tests, under a second).

| Check | Result |
|---|---|
| Earlier in this project: independent second implementation of Hamming + CRC (written blind from the ICD) | 66 checks pass, 54 vectors match, 0 mismatches. All 256 bytes: every single flip corrected, every double flip in one codeword rejected. |
| Independent recomputation of the five reference packets from the ICD text only | 0 mismatches against what the program writes. |
| Mutation testing (410 code mutations) | Old suite caught 68%. 38 new tests (`tests/test_mutation_extra.py`) cover the survivors that mattered (for example a 5th send, NACK 13 after storage, restart behaviour). |
| ICD conformance matrix (30 rules) | 3000 random sequences x 120 steps: no rule violated (never two outstanding commands, IDs strictly increasing and at most FE, at most 4 sends, state saved before every send). |
| Chaos run: 2000 random sessions with random faults, restarts and operator decisions | 8,978 commands, 2,354 restarts, 5,704 executions on the virtual STM32: no command executed twice, no ID reused. Found 1 real defect (a faulty `double_bit` spec) and 3 console crashes; all fixed. |
| Windows / hardware readiness review | Found and fixed: missing `state/` folder, rename retry for locked files, silent garbage bytes, a log that said "sent" when the write failed, port open sequence. |
| Real program run as subprocess, fresh copy, other working directory, Python 3.11 to 3.13 | All 15 scenarios pass; state files and logs behave. Fixed: tracebacks without pySerial, relative state path, `sim busy_for` clock, hex IDs in `fault`. |
| A newcomer following the README literally; a verifier of this report | see the notes at the end of this section |

### Fixed during the audit
Unknown DONE result codes now block (UNCERTAIN) instead of releasing the command; a long stall (laptop sleep)
no longer expires all timers at once; a damaged state file is refused instead of crashing; a state file that cannot
be written rejects the command instead of leaving a half-started one; the port is opened with DTR/RTS low and the
input buffer flushed; every write that fails is logged as failed.

### Still open (decided not to change before hardware; each is also a question in section 6)
* After a restart, a command that was never acknowledged is not re-sent; the GS asks RESULT_REQ and, if the STM32 says "unknown ID", ends UNCERTAIN. The operator can `resend`.
* NACK answers to a RESULT_REQ do not count as an answer for the "3 unanswered" rule (NACK 07 does).
* `PING` and friends accept extra parameter bytes through `tc`; there is no range check on output ids (deliberate: you can test the STM32's NACK 15).
* The simulator cannot produce NACK 12, NACK 03, DONE results 01 to 04 or an STM32 reset.
* In the log, `sent_hex` is `null` when a fault swallowed the message.
