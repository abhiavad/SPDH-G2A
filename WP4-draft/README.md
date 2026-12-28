# WP4 draft: storage and FDIR

Provisional draft. Tested only on a laptop with fake memory, not on an STM32 or a Nano.
The working decisions in `config.h` are not confirmed by Jos, Abhi and Simon yet.

**Goal:** a power cut never loses, repeats or damages a command.

## Read the files in this order

| File | What it does |
| --- | --- |
| `config.h` | All agreed numbers: slots, sizes, states, error codes |
| `memory.h` | The three functions Jos and Abhi write for their board |
| `storage.h`, `storage.cpp` | Save 136 bytes safely and check them when reading |
| `fdir.h`, `fdir.cpp` | Decide what to do with a command. Start with `accept()` |
| `fake_memory.h` | An array that behaves like Flash or EEPROM, and can fail |
| `test.cpp` | All tests |

## Run the tests

In PowerShell, inside this folder:

```powershell
$env:Path = "C:\msys64\mingw64\bin;$env:Path"
g++ -std=c++11 -Wall -static test.cpp fdir.cpp storage.cpp -o test.exe
.\test.exe
```

The last line must say `0 wrong`.

## How a board uses it

1. Once, on the bench: `recover()`, then `provision()`. It is refused while a command is not finished.
2. At every start: `recover()` and `recordReset()`. Do what `recover()` answers.
3. A command arrives: `accept()`. Send the ACK or NACK that it returns.
   After ACK 0x01 (duplicate), also call `getResult()`: if there is a result, send it.
4. `retrieve()`, then `markProcessing()`. If either one fails, do not execute.
5. STM32 only: `markFinalTxPossible()` before the last CAN frame. If it fails, do not send that frame.
6. `complete()` with the result, then send it.
7. STM32 only, when all retries are used and the Nano is silent: `giveUp()`.

## Not done yet

- Real Flash and EEPROM drivers, and all tests on hardware.
- NACK 0x12 (storage full) is never sent: the slots have a fixed size, so they cannot fill up.
- Only the reset counter survives a restart. The other four counters start at 0 again.
- One save uses about 270 bytes of stack. Abhi must check that this fits on the Nano.
- If the marker byte of a finished record is damaged, the older record is used and nobody notices.
