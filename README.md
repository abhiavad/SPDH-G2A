# SPDH-G2A
Flexible telecommand decoder for the Spacecraft Power and Data Handling course at TU Delft

Top-level requirements:
-The system shall comprise of at least a laptop and 2 arduino boards
-The system shall comprise of 2 TC decoders communicating to each other
-The TC decoders shall use the SPI interface to communicate to each other
-The laptop shall upload data comprising only of Capitalised and uncapitalised characters and numbers without special characters to the first TC decoder, which will then transfer it to the second decoder
-There shall be a clear plan on how to verify that the communication is failure-tolerant
-The communication packets shall have start- and stop-bits, and a parity feature
-The system should have a clear automatic health monitoring loop implemented