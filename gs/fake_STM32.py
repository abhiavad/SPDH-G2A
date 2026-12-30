"""Simulated STM32: run this in a second window, before simple_GS.py.

It waits for the ground station, reads each packet and answers with ACK_STORED and
then DONE. It also plays the part of the Nano, which carries out the command.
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
SKIP_DONE = False            # never send DONE

# Things the simulated boards remember while this program runs.
START_TIME = time.monotonic()
outputs = {icd.OUTPUT_ID: 0x00}  # the output starts OFF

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


def answer_packet(link):
    """Read one packet. If it is a good command, answer with ACK_STORED and DONE."""
    received = packets.read_packet(link)
    if received is None:
        return

    header, encoded, crc = received
    payload = packets.check_packet(header, encoded, crc)
    if payload is None:
        return

    packet_type = header[0]
    msg_id = header[1]
    if packet_type not in [icd.TYPE_TC, icd.TYPE_TEST_DATA]:
        print(f"Ignored: type {packet_type:02X} is not a command or test data")
        return
    print(f"RECEIVED message {msg_id}:", meanings.explain_command(packet_type, payload))

    if HEALTH_REPORT_FIRST:
        report = bytes([0x02]) + bytes(26)  # 02 is the Nano, everything else is zero
        send(link, icd.TYPE_TM, 0xFF, report)

    # The replies carry the same message ID as the command.
    reply_id = msg_id
    if WRONG_MESSAGE_ID:
        reply_id = msg_id + 1
    send(link, icd.TYPE_ACK_STORED, reply_id, b"\x00")  # 00 means newly saved

    time.sleep(0.5)  # the real boards need some time too
    done = carry_out(packet_type, payload)
    if not SKIP_DONE:
        send(link, icd.TYPE_DONE, reply_id, done)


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
