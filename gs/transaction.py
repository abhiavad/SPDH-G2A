"""Transaction: what happens between sending a command and its final result."""
import time

import icd
import meanings
import packets
from logbook import log, show


def is_our_reply(reply_type, reply_id, payload, msg_id, command):
    """Return True if this reply belongs to the command that we sent."""
    if reply_id != msg_id:
        return False
    if reply_type == icd.TYPE_DONE:
        return len(payload) >= 2 and payload[1] == command
    return reply_type in [icd.TYPE_ACK_STORED, icd.TYPE_NACK]


def wait_for_result(link, msg_id, command):
    """Read packets until DONE or NACK arrives, or time runs out. Return a sentence."""
    waiting_for = "ACK_STORED"
    seconds = icd.ACK_TIMEOUT
    deadline = time.monotonic() + seconds

    while time.monotonic() < deadline:
        # Nothing there yet: take a short nap and look again.
        if link.in_waiting == 0:
            time.sleep(0.01)
            continue

        # Read one packet. If it is damaged, keep waiting for the next one.
        print()
        received = packets.read_packet(link)
        if received is None:
            continue
        header, encoded, crc = received
        payload = packets.check_packet(header, encoded, crc)
        if payload is None:
            continue

        reply_type = header[0]
        reply_id = header[1]
        raw = icd.SOF + header + encoded + crc + icd.EOF
        meaning = meanings.explain_reply(reply_type, payload)

        # A health report can arrive at any moment. Show it and keep waiting.
        if reply_type == icd.TYPE_TM:
            log("RECEIVED", reply_id, raw, payload, meaning)
            print(meaning)
            continue

        # Never believe a reply that belongs to another command.
        if not is_our_reply(reply_type, reply_id, payload, msg_id, command):
            log("IGNORED", reply_id, raw, payload, meaning)
            print(f"IGNORED, not a reply to our message {msg_id}. ID {reply_id}: {meaning}")
            continue

        log("RECEIVED", reply_id, raw, payload, meaning)
        print(f"Message ID {reply_id}: {meaning}")

        # DONE and NACK are the end. After ACK_STORED we wait for DONE.
        if reply_type in [icd.TYPE_DONE, icd.TYPE_NACK]:
            return meaning
        waiting_for = "DONE"
        seconds = icd.DONE_TIMEOUT
        deadline = time.monotonic() + seconds
        show(f"Now waiting up to {seconds} s for DONE")

    problem = f"No {waiting_for} within {seconds} s, so we don't know if the command was carried out"
    log("ERROR", msg_id, b"", b"", problem)
    return problem
