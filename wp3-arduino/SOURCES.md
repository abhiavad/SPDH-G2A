# Sources used in the WP3 code

Every value and rule in the code has its source next to it, in square brackets. This file explains the notation and lists the sources.

- **Form:** `[ICD 3.1 "ACK for one segment | 250 ms"]` means: section 3.1 of the ICD contains exactly this text. A `|` separates the columns of a table.
- **Check:** `python3 -I tests/check_citations.py <folder with the project documents>` looks up every quote in its source.
- The check proves that a quote exists. It does not prove that the code uses it correctly: the tests and a reader have to do that.

## Notation

| Mark | Source | Version or place |
| --- | --- | --- |
| `ICD` + section | Software ICD v1.0 - UART & CAN | Notion export, 30 December 2026 |
| `WP3` | WP3 - Arduino firmware (Abhi) | The same export |
| `WP4` | WP4 - Memory management & FDIR (Lucho) | The same export |
| `INT` | Integration and verification | The same export |
| `ARCH` | Requirements & system architecture | The same export |
| `WP4-CODE` + file | Lucho's code, copied unchanged to `src/wp4/` | Commit in `src/wp4/SOURCE.txt` |
| `WP2-CODE` + file | Jos's `codec.h` and `codec.cpp`, copied unchanged to `src/wp2/` | Commit in `src/wp2/SOURCE.txt` |
| `WP4-README` | README in Lucho's folder `WP4-draft` | Commit b31d749 |
| `STM32` | Jos's `main.cpp` | `supplied/stm32-main.cpp` in the project folder |
| `LIB` + file | Adafruit MCP2515 0.2.1, CAN 0.2.3, BusIO 1.17.4 | `libraries/` |
| `CORE` + file | Arduino AVR core 1.8.6 | Installed with the Arduino IDE |
| `AVRLIBC` + file | avr-libc, part of the Arduino compiler | Installed with the Arduino IDE |
| `DS` + page | MCP2515 data sheet DS20001801K | See "Outside sources" |
| `AVR` + page | ATmega328P data sheet (Atmel) | See "Outside sources" |
| `DX` | DomoticX: CAN bus information and examples | See "Outside sources" |
| `D-xx` | A decision by Abhi | Table below |
| `P-xx` | Not settled by any document | Table in `README.md` |
| `OWN` | Own choice inside the program. It does not change what the other boards see | - |

## Decisions by Abhi

| No. | Date and time (Delft) | Decision |
| --- | --- | --- |
| D-01 | 30 December 2026, 16:53 | Use the Arduino Uno R3 from now on, not the Nano |
| D-02 | 30 December 2026, 14:20 | Data sheets and official documentation may be used |
| D-03 | 30 December 2026, 12:54 | What is quick to change later may wait, if comments and documentation say so |
| D-04 | 30 December 2026, 17:06 | One WP3 code base that grows into the final version. Teammates' updates can be pulled without breaking it |
| D-05 | 30 December 2026, 17:41 | Write as little new code as possible. Use a teammate's tested code unchanged when it works, under version control |

## Outside sources

These are not in the project folder. The quotes were read in the source on 30 December 2026.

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
