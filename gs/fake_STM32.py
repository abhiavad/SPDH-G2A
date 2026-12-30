"""Simulated STM32: run this in a second window, before simple_GS.py.

It waits for the ground station, reads each packet and answers with ACK_STORED.
"""
import os
import socket

import icd
import logbook
import meanings
import packets

# Where the ground station can find us. Must match PORT in settings.py.
ADDRESS = ("127.0.0.1", 5000)

# Use our own log file, so that we don't write in the one of the ground station.
logbook.LOG_FILE = os.path.join(logbook.SCRIPT_FOLDER, "fake_stm32_log.csv")


def answer_packet(link):
    """Read one packet. If it is a good command, answer with ACK_STORED."""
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

    # Status 00 means: newly saved. The message ID is the same as in the command.
    reply = packets.build_packet(icd.TYPE_ACK_STORED, msg_id, b"\x00")
    link.write(reply)
    link.flush()  # send it now, do not wait for more bytes
    print(f"ANSWERED message {msg_id}: ACK_STORED")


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
