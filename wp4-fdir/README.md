# WP4: Storage and FDIR

This code saves every command, so that a power cut never loses, repeats or damages it. It also decides what a board answers and what it does after a restart. The same files run on the STM32 and on the Arduino.

Jos and Abhi only write three small functions for their own memory: read, write and prepare ([memory.h](memory.h)).

## Status

| What | Status |
|---|---|
| Storage and FDIR code | Finished. All tests pass on a laptop with fake Flash and fake EEPROM |
| Arduino EEPROM (Abhi) | Works with the previous version of these files, also on a real Uno |
| STM32 Flash (Jos) | Not written yet |

## Files

| File | What it does |
|---|---|
| `config.h` | All numbers: slots, sizes, states, error codes |
| `memory.h` | The three functions that each board must have |
| `storage.h`, `storage.cpp` | Save 136 bytes safely, and check them when reading |
| `fdir.h`, `fdir.cpp` | Decide what to do with a command. Start reading at `accept()` |
| `fake_memory.h` | Only for the tests: an array that behaves like Flash or EEPROM, and can fail |
| `test.cpp` | Only for the tests: all tests |

A board needs only the first six files. Do not copy `test.cpp` to a board: it has its own `main()`.

## How to test

In PowerShell, inside this folder:

```powershell
$env:Path = "C:\msys64\mingw64\bin;$env:Path"
g++ -std=c++11 -Wall -static test.cpp fdir.cpp storage.cpp -o test.exe
.\test.exe
```

The last line must say `86557 checks, 0 wrong`.

## How a board uses it

| When | Call | Then |
|---|---|---|
| Once, by a person | `recover()`, then `provision()` | The memory is empty and ready. Refused while a command is not finished |
| Every start | `recover()` and `recordReset()` | Do what `recover()` answers. `lastId()` tells which command is saved |
| A command arrives | `accept()` | Send the ACK_STORED or NACK that it returns. After code 01 (duplicate), also send the result if `getResult()` has one |
| Before using a command | `retrieve()`, then `markProcessing()` | If one fails, do not execute. Try again when the command is repeated |
| There is a result | `complete()` | Send the result only if this worked |
| Someone asks for a result | `getResult()` | Send the result, or a NACK with the error code |

Only the STM32 also needs these:

| When | Call | Then |
|---|---|---|
| Before the last CAN frame | `markFinalTxPossible()` | If it fails, do not send that frame |
| All retries used, Arduino silent | `giveUp()` | Saves result 03 (surely not executed) or 04 (nobody knows) |
| A person checked what happened after a 04 | `reconcile()` | New commands are allowed again |

## What fits with whom

| Who | What we share |
|---|---|
| Simon | Same error codes, result codes and length limit as `gs/icd.py`. `accept()` gives the same answers as `compare_with_saved()` in `gs/fake_STM32.py` |
| Abhi | File names, function names and the 136 bytes are the same as in `wp3-arduino/src/wp4_lucho`, so `take_updates.py` can take this folder. Keep all files directly in this folder, because that script does not look in subfolders |
| Jos | Same CRC as `codec.h`. Ours is called `crc16()` and Jos's `codec::crc16()`. In a file that includes both, write `codec::crc16()` in full, without `using namespace codec` |

For Jos, about the Flash functions:

- Give each of the slots 0 to 3 its own sector. `prepare()` erases that sector.
- `write()` must not erase. We write 00 over the marker of an old record before the erase. Please test on the real chip that this works.
- Use one `Fdir` from one thread only, because it has no lock.
- Saving waits for the Flash, so do not do it in the thread that handles the CAN timing.

## Still open

- What the ground station sends to clear a result 04. The ICD has no message for it, so now a person calls `reconcile()`.
- Only the reset counter survives a restart. The other four counters start at 0 again.
- The first start after `provision()` also counts as a reset.
- NACK 12 (storage full) is never sent, because the slots have a fixed size and cannot fill up.
- If the marker byte of the newest record is damaged, the older record is used and nobody notices.
- One save uses about 270 bytes of stack.
