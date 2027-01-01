"""Simulated STM32: run this in a second window, before simple_GS.py.

It waits for the ground station and checks each packet. A good command gets ACK_STORED
and then DONE, anything else gets a NACK with the reason. It also plays the part of the
Nano, which carries out the command.
"""
import os
import socket
import time

import error_protection
import icd
import logbook
import meanings
import packets

# Where the ground station can find us. Must match PORT in settings.py.
ADDRESS = ("127.0.0.1", 5000)

# Switches for experiments. Change one to True, save, and start this program again.
HEALTH_REPORT_FIRST = False  # send a health report before the ACK_STORED
WRONG_MESSAGE_ID = False     # answer with a message ID that is 1 too high
SKIP_DONE = False            # carry out a new command, but lose its DONE
NEVER_FINISH = False         # save a new command, but never carry it out

# Things the simulated boards remember while this program runs.
START_TIME = time.monotonic()
outputs = {icd.OUTPUT_ID: 0x00}  # the output starts OFF

# The last command that we accepted, and its result. The real STM32 keeps this in Flash.
# Here it is forgotten when this program stops, just like clearing the board.
saved = {"id": None, "type": None, "payload": None, "done": None}

# Use our own log file, so that we don't write in the one of the ground station.
logbook.LOG_FILE = os.path.join(logbook.SCRIPT_FOLDER, "fake_stm32_log.csv")


def send(link, packet_type, msg_id, payload):
    """Build a packet and send it now."""
    link.write(packets.build_packet(packet_type, msg_id, payload))
    link.flush()  # do not wait for more bytes
    print(f"ANSWERED message {msg_id}:", meanings.explain_reply(packet_type, payload))


def carry_out(packet_type, payload):
    """Do what the Nano would do. Return the payload of the DONE packet."""
    if packet_type == icd.TYPE_TEST_DATA:
        crc = error_protection.crc16(payload)
        data = len(payload).to_bytes(2, "big") + crc.to_bytes(2, "big")
        return bytes([0x00, icd.CMD_TEST_DATA]) + data

    command = payload[0]
    data = b""  # PING has no result data
    if command == icd.CMD_GET_STATUS:
        uptime = int(time.monotonic() - START_TIME)
        data = b"\x00\x01" + uptime.to_bytes(2, "big") + b"\x00\x00"  # healthy, ready
    if command == icd.CMD_SET_OUTPUT:
        outputs[payload[1]] = payload[2]
        data = payload[1:3]
    if command == icd.CMD_GET_OUTPUT:
        data = bytes([payload[1], outputs[payload[1]]])
    if command == icd.CMD_GET_FAULT_COUNTERS:
        data = bytes(20)  # five counters of 4 bytes, all zero
    return bytes([0x00, command]) + data  # 00 means success


def find_damage(encoded):
    """A packet was damaged. Return the error code that says how."""
    logbook.show("Decode it once more, to find the reason for the NACK:")
    for i in range(0, len(encoded), 2):
        if error_protection.hamming_decode(encoded[i:i + 2]) is None:
            return icd.ERR_HAMMING
    return icd.ERR_CRC


def check_command(packet_type, payload):
    """Return an error code if we cannot carry out this command, or None if we can."""
    if packet_type == icd.TYPE_TEST_DATA:
        if len(payload) == 0:
            return icd.ERR_LENGTH
        if not payload.isalnum():
            return icd.ERR_CHARACTER
        return None

    if len(payload) == 0:
        return icd.ERR_LENGTH
    command = payload[0]
    if command not in icd.COMMAND_LENGTHS:
        return icd.ERR_COMMAND
    if len(payload) != icd.COMMAND_LENGTHS[command]:
        return icd.ERR_LENGTH
    if command in [icd.CMD_SET_OUTPUT, icd.CMD_GET_OUTPUT] and payload[1] != icd.OUTPUT_ID:
        return icd.ERR_PARAMETER
    if command == icd.CMD_SET_OUTPUT and payload[2] not in icd.STATE_NAMES:
        return icd.ERR_PARAMETER
    return None


def compare_with_saved(msg_id, packet_type, payload):
    """Return an error code if the ID does not fit the saved command, or None (ICD 3.3)."""
    if saved["id"] is None:
        return None  # nothing saved yet, so every ID is fine
    if msg_id < saved["id"]:
        return icd.ERR_OLD_ID
    if msg_id == saved["id"]:
        if packet_type == saved["type"] and payload == saved["payload"]:
            return None  # the same command again, so this is a retry
        return icd.ERR_ID_CONFLICT
    if saved["done"] is None:
        return icd.ERR_BUSY  # a new command, but the previous one is not finished
    return None


def refuse(link, msg_id, error):
    """Send a NACK with the reason."""
    send(link, icd.TYPE_NACK, msg_id, bytes([error]))


def answer_packet(link):
    """Read one packet, check it, and answer it."""
    received = packets.read_packet(link)
    if received is None:
        return  # not a complete packet, so we don't know what to answer

    header, encoded, crc = received
    packet_type = header[0]
    msg_id = header[1]

    # The replies carry the same message ID as the command.
    reply_id = msg_id
    if WRONG_MESSAGE_ID:
        reply_id = msg_id + 1

    # Question 1: did it arrive undamaged?
    payload = packets.check_packet(header, encoded, crc)
    if payload is None:
        return refuse(link, reply_id, find_damage(encoded))
    if packet_type not in [icd.TYPE_TC, icd.TYPE_TEST_DATA]:
        print(f"Ignored: type {packet_type:02X} is not a command or test data")
        return

    # Question 2: is it a command that we can carry out?
    error = check_command(packet_type, payload)
    if error is not None:
        return refuse(link, reply_id, error)
    print(f"RECEIVED message {msg_id}:", meanings.explain_command(packet_type, payload))

    # Question 3: does the ID fit the command that we saved last?
    error = compare_with_saved(msg_id, packet_type, payload)
    if error is not None:
        return refuse(link, reply_id, error)

    if HEALTH_REPORT_FIRST:
        report = bytes([0x02]) + bytes(26)  # 02 is the Nano, everything else is zero
        send(link, icd.TYPE_TM, 0xFF, report)

    if msg_id == saved["id"]:
        # A retry: confirm again and repeat the saved result, but carry out nothing.
        print("I already have this command, so I do NOT carry it out again")
        send(link, icd.TYPE_ACK_STORED, reply_id, b"\x01")  # 01 means already saved
        if saved["done"] is not None:
            send(link, icd.TYPE_DONE, reply_id, saved["done"])
        return

    # A new command: save it, confirm, carry it out, save the result.
    saved["id"] = msg_id
    saved["type"] = packet_type
    saved["payload"] = payload
    saved["done"] = None
    send(link, icd.TYPE_ACK_STORED, reply_id, b"\x00")  # 00 means newly saved
    if NEVER_FINISH:
        return
    time.sleep(0.5)  # the real boards need some time too
    saved["done"] = carry_out(packet_type, payload)
    if SKIP_DONE:
        print("The DONE of this command gets lost on purpose")
        return
    send(link, icd.TYPE_DONE, reply_id, saved["done"])


def wait_for_ground_station(server):
    """Wait until simple_GS.py connects. Return the connection."""
    while True:
        try:
            connection, _ = server.accept()
            return connection
        except TimeoutError:
            pass  # nobody yet, so try again. This lets Ctrl+C stop the program.


def run():
    """Serve one ground station after another, until Ctrl+C."""
    server = socket.create_server(ADDRESS)
    server.settimeout(1)
    print("Simulated STM32 is running. Press Ctrl+C to stop.")

    while True:
        connection = wait_for_ground_station(server)
        print()
        print("--- Ground station connected ---")
        link = connection.makefile("rwb")
        try:
            # peek waits for a byte without taking it. Empty means: disconnected.
            while link.peek(1) != b"":
                answer_packet(link)
        except ConnectionError:
            pass  # the ground station stopped suddenly
        print("--- Ground station disconnected ---")
        connection.close()


try:
    run()
except KeyboardInterrupt:
    print("Stopped.")
