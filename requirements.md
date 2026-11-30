# Top-Level System Requirements

**ID Convention:** `REQ-SYS-XX` denotes a Level-1 (top-level) system requirement. Lower-level (child) requirements derived from these shall use hierarchical numbering: `REQ-SYS-XX.Y` (e.g., `REQ-SYS-03.1`, `REQ-SYS-03.2`) or domain-tagged child IDs (`REQ-SYS-03-HW-01`, `REQ-SYS-03-SW-01`).

| ID | Domain | Requirement Statement | Priority / Status |
| :--- | :--- | :--- | :--- |
| **REQ-SYS-01** | Hardware Architecture | The system shall comprise of at least a laptop and 2 Arduino boards. | Mandatory (`shall`) |
| **REQ-SYS-02** | System Architecture | The system shall comprise of 2 TC decoders communicating to each other. | Mandatory (`shall`) |
| **REQ-SYS-03** | Communication Interface | The TC decoders shall use the SPI interface to communicate to each other. | Mandatory (`shall`) |
| **REQ-SYS-04** | Data Handling & Flow | The laptop shall upload data comprising only of ASCII symbols to the first TC decoder, which will then transfer it to the second decoder. | Mandatory (`shall`) |
| **REQ-SYS-05** | Verification & Fault Tolerance | There shall be a clear plan on how to verify that the communication is failure (and fault)-tolerant. | Mandatory (`shall`) |
| **REQ-SYS-06** | Packet Protocol | The communication packets shall have start- and stop-bits, and parity bits. | Mandatory (`shall`) |
| **REQ-SYS-07** | Health Monitoring | The system should have a clear automatic health monitoring loop implemented. | Desirable (`should`) |
| **REQ-SYS-08** | Bus Monitoring | The system shall include a bus monitor in parallel to the connection between the 2 decoders. | **TBD** — Check relevance with tutor |