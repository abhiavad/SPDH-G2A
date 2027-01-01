# Sources used in the WP3 code

Every value and rule in the code has its source next to it, in square brackets. This file explains the notation and lists the sources.

- **Form:** `[ICD 3.1 "ACK for one segment | 250 ms"]` means: section 3.1 of the ICD contains exactly this text. A `|` separates the columns of a table.
- **Check:** every quote was looked up in its source with a script, on 1 January 2027. That proves that a quote exists, not that the code uses it correctly. The tests and a reader have to do that.

## Notation

| Mark | Source | Version or place |
| --- | --- | --- |
| `ICD` + section | Software ICD v1.0 - UART & CAN | Project page, version of 30 December 2026 |
| `WP3` | WP3 - Arduino firmware (Abhi) | Project page, same date |
| `WP4` | WP4 - Memory management & FDIR (Lucho) | Project page, same date |
| `INT` | Integration and verification | Project page, same date |
| `ARCH` | Requirements & system architecture | Project page, same date |
| `WP4-CODE` + file | Lucho's code, copied unchanged to `src/wp4_lucho/` | Commit in `src/wp4_lucho/SOURCE.txt` |
| `WP2-CODE` + file | Jos's `codec.h` and `codec.cpp`, copied unchanged to `src/wp2_jos/` | Commit in `src/wp2_jos/SOURCE.txt` |
| `WP4-README` | README in Lucho's folder `WP4-draft` | Commit in `src/wp4_lucho/SOURCE.txt` |
| `STM32` | Jos's `main.cpp` | `stm32-mbed/src/main.cpp` on `main` |
| `LIB` + file | The Adafruit libraries | `libraries/` |
| `CORE` + file | Arduino AVR core | Installed with the Arduino IDE |
| `AVRLIBC` + file | avr-libc, part of the Arduino compiler | Installed with the Arduino IDE |
| `DS` + page | MCP2515 data sheet DS20001801K | See "Outside sources" |
| `AVR` + page | ATmega328P data sheet (Atmel) | See "Outside sources" |
| `DX` | DomoticX: CAN bus information and examples | See "Outside sources" |
| `D-xx` | A design decision | Table below |
| `P-xx` | Not settled by any document | Table in `README.md` |
| `OWN` | Own choice inside the program. It does not change what the other boards see | - |

## Design decisions

| No. | Date | Decision |
| --- | --- | --- |
| D-01 | 30 December 2026 | The target board is an Arduino Uno R3, not the Nano that the ICD names |

## Outside sources

The quotes were read in the source on 30 December 2026.

| Mark | Text in the source |
| --- | --- |
| DS p.15 | If the message transmission fails, the TXREQ bit will remain set. |
| DS p.49 | TEC: TRANSMIT ERROR COUNTER REGISTER (ADDRESS: 1Ch) |
| DS p.49 | REC: RECEIVE ERROR COUNTER REGISTER (ADDRESS: 1Dh) |
| DS p.65 | The READ instruction is started by lowering the CS pin. |
| DS p.65 | The READ operation is terminated by raising the CS pin (Figure 12-2). |
| DS p.67 | Reads data from the register beginning at selected address. (Instruction format 0000 0011) |
| AVR p.20 | The EEPROM has an endurance of at least 100,000 write/erase cycles. |
| AVR p.25 | EEPROM write (from CPU) \| 26,368 \| 3.3ms |
| DX | CS \| D10 |
| DX | INT \| D2 |

- DS: https://cdn.sparkfun.com/assets/1/0/e/4/0/MCP2515-Family-Data-Sheet-DS20001801K.pdf
- AVR: https://cse.unl.edu/~carrick/courses/2012/236/atmega328_full_datasheet.pdf (a copy of the Atmel data sheet on a university site)
- DX: https://domoticx.net/docs/can-bus-informatie-voorbeelden/
