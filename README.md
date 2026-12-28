# SPDH-G2A — Flexible Telecommand Decoder

The objective is to develop a fault-tolerant system capable of transferring, storing and executing telecommands, while detecting and recovering from communication errors and node resets.

## System Architecture

Laptop (Ground Station)
         ↕ UART
STM32 Nucleo-F446ZE ── External SPI Flash
         ↕ CAN
Arduino Nano ───────── Internal EEPROM

- **Laptop:** Sends commands and receives results and telemetry.
- **STM32:** Validates, stores and forwards commands using Mbed OS.
- **Arduino Nano:** Validates, stores and executes commands.
- **Flash and EEPROM:** Retain commands and fault information across resets.

## Communication Interfaces

| Interface | Connection | Settings |

| ICD-01 | Laptop ↔ STM32 | UART, 115200 baud, 8E1 |
| ICD-02 | STM32 ↔ Arduino | CAN, 125 kbit/s, 11-bit identifiers |

Both interfaces use Hamming SECDED for error correction and CRC-16 for data integrity. Messages exceeding the CAN frame capacity are divided into numbered segments.

## Fault Detection, Isolation and Recovery (FDIR)

The system follows a common procedure:

1. Receive and validate the command.
2. Store the command in non-volatile memory.
3. Acknowledge successful storage.
4. Retrieve, verify and execute the command.
5. Store and report the result.

The system also implements retransmissions, duplicate detection,
fault counters, periodic heartbeat messages and reset recovery.

## Work Packages

| WP | Responsible | Description |

| WP1 | Simon | Ground station and UART communication |
| WP2 | Jos | STM32 firmware, CAN communication and scheduling |
| WP3 | Abhi | Arduino firmware and command execution |
| WP4 | Lucho | Memory management and FDIR |

## Testing

- Normal command transmission and execution.
- Transmission of 100 alphanumeric characters.
- Error injection on both UART and CAN interfaces.
- Hamming error correction and CRC error detection.
- Lost messages, retransmissions and duplicate detection.
- Memory integrity and recovery after node resets.
- Health monitoring and telemetry.