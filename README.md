# SPDH-G2A
Flexible telecommand decoder for the Spacecraft Power and Data Handling course at TU Delft

**Top-level requirements:**<br>
<ul>
<li>The system shall comprise of at least a laptop and 2 arduino boards</li>
<li>The system shall comprise of 2 TC decoders communicating to each other</li>
<li>The TC decoders shall use the SPI interface to communicate to each other</li>
<li>The laptop shall upload data comprising only of Capitalised and uncapitalised characters and numbers without special characters to the first TC decoder, which will then transfer it to the second decoder</li>
<li>There shall be a clear plan on how to verify that the communication is failure-tolerant</li>
<li>The communication packets shall have start- and stop-bits, and a parity feature</li>
<li>The system should have a clear automatic health monitoring loop implemented</li>
</ul> 

SYS-01
The system shall contain an operator computer, a telecommand encoder node and a decoder node

SYS-02
The operator shall be able to submit commands and log received telemetry

SYS-03
The encoder and decoder nodes shall communicate using Classical CAN

SYS-04
Each Arduino shall interface with its CAN controller using SPI

SYS-05
The system shall support transmission and reconstruction of messages containing at least 100 alphanumeric characters

SYS-06
The final maximum message length shall be defined after memory and performance verification

SYS-07
The system shall packetise messages that exceed the payload capacity of a single CAN frame

SYS-08
The system shall distinguish telecommands, acknowledgements, telemetry and diagnostic messages

SYS-09
The decoder shall validate messages before accepting or executing them

SYS-10
The system shall detect corrupted, missing, duplicated and unexpected message segments

SYS-11
The system shall implement error detection and error recovery, including retransmission where appropriate

**SYS-12*
**The system shall implement and verify an error-correction mechanism, with Hamming SECDED proposed*

SYS-13
The decoder shall perform autonomous health monitoring

SYS-14
Both CAN nodes shall provide periodic heartbeat information

SYS-15
The operator shall receive communication and execution results

SYS-16
The system shall detect defined communication and node faults and enter a controlled recovery or failure state

SYS-17
Each implemented requirement shall be linked to a verification test

**Standard CAN frame**

-Start of Frame (SOF)
**-CAN identifier and arbitration information*
-Data Length Code (DLC)
**-Data field containing 0–8 bytes*
-CAN CRC and acknowledgement fields
-End of Frame (EOF)

-> CAN identifiers (11 bits)
0x100   TC_START        Uno → Nano          Start of a new telecommand (message ID, length, encoding mode and CRC)

0x101   TC_DATA         Uno → Nano          Telecommand data segment (sequence number and up to 6 data bytes)

0x102   STATUS_REQ      Uno → Nano          Request health and communication telemetry from the Nano

0x110   ACK             Nano → Uno          Acknowledge successful reception of a segment

0x111   NACK            Nano → Uno          Reject a segment and report the error code

0x112   TC_RESULT       Nano → Uno          Report final message validation and command execution result

0x210   TM_STATUS       Nano → Uno          System telemetry (health, errors and fault-correction statistics)

0x211   TM_IMU          Nano → Uno          Sensor telemetry (acceleration measurements from optional IMU) ***

0x300   HEARTBEAT_UNO   Uno → CAN bus       Periodic alive signal from Uno (health and uptime)

0x301   HEARTBEAT_NANO  Nano → CAN bus      Periodic alive signal from Nano (health and uptime)

*** optional if we decide to include an inertial measurement unit

>> TC_START — CAN ID 0x100

The START frame describes the complete message before any message data is transmitted.

Data byte   Field           Description

0           VERSION         Protocol version, initially 0x01

1           MSG_ID          Message identifier

2           FLAGS           Encoding and command flags (bit 0: parity only {0}, parity + Hamming SECDED {1}; bit 1: whether the message is a generic data message {0} or an executable telecommand {1}; bits 2-7: unused)

3           MSG_LEN_H       Message length, high byte

4           MSG_LEN_L       Message length, low byte

5           TOTAL_FRAMES    Number of DATA frames

6           CRC_H           Original-message CRC-16, high byte

7           CRC_L           Original-message CRC-16, low byte

>> TC_DATA — CAN ID 0x101

Data byte   Field           Description

0           MSG_ID          Identifier from TC_START

1           SEQ             Segment sequence number, starting at 0

2–7         DATA            Up to six encoded data bytes

>> ACK — CAN ID 0x110

Byte    Field

0       MSG_ID

1       SEQ         0xFF: for acknowledgement of TC_START

2       STATUS      0x00: Accepted, 0x01: Duplicate already accepted

>> NACK — CAN ID 0x111

Byte    Field

0       MSG_ID

1       SEQ or expected SEQ

2       ERROR_CODE: check error codes

*** When a corrupted frame cannot be reliably identified, the receiver shall discard it and allow the sender's timeout mechanism to trigger recovery

>> TC_RESULT — CAN ID 0x112

Byte    Field

0       MSG_ID

1       RESULT_CODE     0x00: message verified and accepted; requested action completed, if applicable
                        0x01: message verified, but requested command was not supported
                        0x02: command failed during execution

2       Final SEQ

>> STATUS_REQ — CAN ID 0x102

The Uno may request a status update using a frame with no data:

DLC = 0

The Nano shall respond with TM_STATUS.

>> TM_STATUS — CAN ID 0x210

Byte        Field       Description

0       HEALTH              0x00: healthy, 0x01: degraded, 0x02: error

1       FLAGS               Node status flags

2       LAST_ERROR          Most recent application error

3       PACKETS_OK          Accepted DATA-segment count

4       CRC_ERRORS          Complete-message CRC failures

5       FEC_CORRECTED       Corrected Hamming codewords

6       CAN_TEC             CAN transmit error counter

7       CAN_REC             CAN receive error counter


STATUS_FLAGS:

Bit     Meaning

0       Receiver ready

1       Message currently being received

2       IMU available

3       CAN controller error state detected

4       Previous node reset detected

5–7     Reserved

The Nano shall update its health information autonomously and transmit a STATUS frame periodically, initially every five seconds, or when requested

>> TM_IMU — CAN ID 0x211 (optional)

If an IMU is installed, the Nano may transmit acceleration measurements

Byte    Field           Description

0       SAMPLE_ID       Measurement sequence number

1       SENSOR_FLAGS    Sensor status

2–3     AX              Signed 16-bit X acceleration, in mg

4–5     AY              Signed 16-bit Y acceleration, in mg

6–7     AZ              Signed 16-bit Z acceleration, in mg

All signed 16-bit measurements shall use two's-complement representation, high byte first.

For example, 1000 represents approximately 1 g when expressed in milligravity units.

The actual sensor scaling shall be implemented consistently with the selected IMU.

>> Heartbeat_Uno: 0x300
>> Heartbeat_Nano: 0x301

Byte    Field           Meaning

0       HEALTH          Current node health

1       LAST_MSG_ID     Last active or processed message

2       UPTIME_H        Uptime seconds, high byte

3       UPTIME_L        Uptime seconds, low byte

Uptime wraps after 65,535 seconds.

A short message sent periodically (e.g. every second) by each Arduino to indicate that it is still running. If the STM32 supervisor stops receiving these messages for a defined period (e.g. 3 seconds), it assumes a possible node or communication failure and triggers an alert or recovery action.

**ERROR CODES**

Code        Name                    Meaning

0x00        NO_ERROR                No reported fault

0x01        CRC_ERROR               Complete-message CRC mismatch

0x02        FEC_UNCORRECTABLE       Hamming detected an uncorrectable error

0x03        SEQUENCE_ERROR          Unexpected or missing DATA segment

0x04        INVALID_LENGTH          Length or frame count is invalid

0x05        UNSUPPORTED_VERSION     Unknown protocol version

0x06        INVALID_COMMAND         Unsupported executable command

0x07        RECEIVER_BUSY           Receiver cannot accept a new transfer

0x08        EXECUTION_ERROR         Command execution failed

0x09        MESSAGE_TIMEOUT         Incomplete transfer exceeded timeout

0x0A        INVALID_CHARACTER       Character outside allowed ASCII set

0x0B        LINK_TIMEOUT            Expected acknowledgement not received

0x0C        SENSOR_ERROR            Optional sensor unavailable or invalid

0x0D        STORAGE_ERROR           Optional storage failure

0x0E        RESET_DETECTED          Node restarted unexpectedly

0x0F        INVALID_FLAGS           Unsupported encoding options

0x10        CAN_BUS_OFF             Controller entered bus-off state

0x11        HEARTBEAT_MISSING       Supervisor detected missing heartbeat

**Fault injection and verification**
