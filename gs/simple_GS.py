"""Ground station: the file you run.

Choose a message, build the packet, send it, read the reply, check it and explain it.
"""
import sys

import serial

import error_protection
import icd
import meanings
import packets
import settings
from logbook import hex_text, log, show


def choose_message():
    """Ask the operator what to send. Return the packet type and the payload."""
    print("1 = PING")
    print("2 = GET_STATUS")
    print("3 = SET_OUTPUT")
    print("4 = GET_OUTPUT")
    print("5 = GET_FAULT_COUNTERS")
    print("6 = TEST_DATA (your own text)")
    choice = input("What do you want to send? ")

    if choice == "1":
        return icd.TYPE_TC, bytes([icd.CMD_PING])
    if choice == "2":
        return icd.TYPE_TC, bytes([icd.CMD_GET_STATUS])
    if choice == "3":
        state = input("0 = OFF, 1 = ON: ")
        if state != "0" and state != "1":
            sys.exit("The state must be 0 or 1. Nothing was sent.")
        return icd.TYPE_TC, bytes([icd.CMD_SET_OUTPUT, icd.OUTPUT_ID, int(state)])
    if choice == "4":
        return icd.TYPE_TC, bytes([icd.CMD_GET_OUTPUT, icd.OUTPUT_ID])
    if choice == "5":
        return icd.TYPE_TC, bytes([icd.CMD_GET_FAULT_COUNTERS])
    if choice == "6":
        text = input("Text (1 to 100 letters and digits): ")
        if len(text) > icd.MAX_LENGTH or not text.isascii() or not text.isalnum():
            sys.exit("Use 1 to 100 characters: A-Z, a-z, 0-9. Nothing was sent.")
        return icd.TYPE_TEST_DATA, text.encode("ascii")

    sys.exit("Please choose 1 to 6. Nothing was sent.")


# Check our two functions against known answers from the ICD.
print("CRC check:    ", error_protection.crc16(b"123456789") == 0x29B1)
print("Hamming check:", error_protection.hamming_encode(0x41) == bytes.fromhex("14 84"))

print()
print("--- 1. Choose ---")
packet_type, payload = choose_message()
show(f"Packet type:      {packet_type:02X}")
show(f"Original payload: {hex_text(payload)}")

print()
print("--- 2. Build ---")
packet = packets.build_packet(packet_type, settings.MSG_ID, payload)
show(f"Complete packet:  {hex_text(packet)}")
show(f"Packet length:    8 + 2 x {len(payload)} = {len(packet)} bytes")

print()
print("--- 3. Send ---")
link = serial.serial_for_url(
    settings.PORT,
    baudrate=115200,
    bytesize=serial.EIGHTBITS,
    parity=serial.PARITY_EVEN,
    stopbits=serial.STOPBITS_ONE,
    timeout=2,  # seconds, from the ICD
)

# Log first: if the log file cannot be written, nothing is sent.
log("SENT", settings.MSG_ID, packet, payload, meanings.explain_command(packet_type, payload))
#link.write(packet)
#link.write(packet[:-2] + bytes([packet[-2] ^ 0x01]) + packet[-1:])
link.write(packet[:6] + bytes([packet[6] ^ 0x21]) + packet[7:]) #double bitflip

print("Sent:", hex_text(packet))

print()
print("--- 4. Read ---")
received = packets.read_packet(link)
link.close()

if received is None:
    sys.exit("No valid packet was received.")

header, encoded, crc = received

print()
print("--- 5. Repair and check ---")
received_payload = packets.check_packet(header, encoded, crc)

if received_payload is None:
    sys.exit("No valid packet was received.")

print("Received payload:", hex_text(received_payload))

print()
print("--- 6. Meaning ---")
reply_type = header[0]
reply_id = header[1]
meaning = meanings.explain_reply(reply_type, received_payload)
print(f"Message ID {reply_id}:", meaning)

received_packet = icd.SOF + header + encoded + crc + icd.EOF
log("RECEIVED", reply_id, received_packet, received_payload, meaning)
